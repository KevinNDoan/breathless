//! Local library search. Index the plain text only, never rich text archives,
//! revision history or embedded images. A preview and a committed query use
//! the same ranking without changing the active editor/selection as you type.
#[path = "query.rs"]
mod query;
use crate::journal::{Entry, FileKind, Journal};
use std::{cell::RefCell, collections::HashMap};
use unicode_normalization::UnicodeNormalization;

type OldParts = HashMap<String, Part>;
#[derive(Default)]
pub struct SearchIndex(
    RefCell<HashMap<u64, Document>>,
    RefCell<HashMap<u64, OldParts>>,
);

struct Document {
    title: String,
    body: String,
    length: usize,
    parts: Vec<Part>,
}

pub struct Hit<'a> {
    pub entry: &'a Entry,
    offset: Option<usize>,
    score: f64,
    pub scope: String,
    pub target: String,
    excerpt: Option<String>,
}

fn folded(text: &str) -> String {
    if text.is_ascii() {
        return text.to_ascii_lowercase();
    }
    text.chars()
        .flat_map(char::to_lowercase)
        .nfd()
        .filter(|ch| !matches!(ch, '\u{300}'..='\u{36f}'))
        .collect()
}

impl Document {
    fn index(entry: &Entry, previous: Option<OldParts>) -> Self {
        Self {
            title: folded(entry.display_title()),
            body: folded(&entry.body),
            length: entry.body.split_whitespace().count(),
            parts: project_parts(entry, previous.unwrap_or_default()),
        }
    }
}

// Quoted phrases must be contiguous. Terms can span titles and text.
fn terms(query: &str) -> Vec<String> {
    let mut inside_quotes = false;
    let mut terms = Vec::new();
    let mut current = String::new();
    for c in query.chars().chain([' ']) {
        if c == '"' {
            inside_quotes = !inside_quotes;
        } else if c.is_whitespace() && !inside_quotes {
            if !current.is_empty() && !terms.contains(&current) {
                terms.push(std::mem::take(&mut current));
            }
            current.clear();
        } else {
            current.push(c);
        }
    }
    if !current.trim().is_empty() {
        terms.push(current.trim().to_owned());
    }
    terms
}

// Favor complete tokens while retaining prefix/infix search for partial
// titles, programming languages, LaTeX commands and non-segmented scripts.
fn frequency(text: &str, term: &str) -> (f64, Option<usize>) {
    let mut count = 0.0;
    let mut best = 0.0;
    let mut offset = None;
    for (start, _) in text.match_indices(term) {
        let previous = text[..start].chars().next_back();
        let next = text[start + term.len()..].chars().next();
        let weight = if previous.is_some_and(char::is_alphanumeric) {
            0.2
        } else if next.is_some_and(char::is_alphanumeric) {
            0.65
        } else {
            1.0
        };
        if weight > best {
            offset = Some(start);
            best = weight;
        }
        count += weight;
    }
    (count, offset)
}

impl SearchIndex {
    // Reuse the normal phrase and relevance rules. This temporary
    // index never reads rich archives or replaces cached full-text records.
    pub fn preview_metadata<'a>(entries: Vec<&'a Entry>, query: &str) -> Vec<Hit<'a>> {
        let metadata = Self::default();
        for entry in &entries {
            metadata.0.borrow_mut().insert(
                entry.id,
                Document {
                    title: folded(entry.display_title()),
                    body: String::new(),
                    length: 0,
                    parts: Vec::new(),
                },
            );
        }
        metadata.rank(entries, query)
    }

    pub fn invalidate(&self, id: u64) {
        if let Some(doc) = self.0.borrow_mut().remove(&id) {
            if !doc.parts.is_empty() {
                self.1.borrow_mut().insert(
                    id,
                    doc.parts.into_iter().map(|p| (p.key.clone(), p)).collect(),
                );
            }
        }
    }

    pub fn retain_unchanged(&mut self, old: &Journal, new: &Journal) {
        let keys: Vec<_> = self.0.get_mut().keys().copied().collect();
        for id in keys {
            let changed = match (old.entry(id), new.entry(id)) {
                (Some(a), Some(b)) => {
                    a.title != b.title
                        || a.body != b.body
                        || a.kind != b.kind
                        || (a.kind != FileKind::Document && a.rtfd != b.rtfd)
                }
                _ => true,
            };
            if changed {
                self.invalidate(id);
            }
        }
        self.1.get_mut().retain(|id, _| new.entry(*id).is_some());
    }

    pub fn rank<'a>(&self, entries: Vec<&'a Entry>, query: &str) -> Vec<Hit<'a>> {
        self.rank_until(entries, query, &|| false)
    }
    pub(crate) fn rank_until<'a>(
        &self,
        entries: Vec<&'a Entry>,
        query: &str,
        cancelled: &dyn Fn() -> bool,
    ) -> Vec<Hit<'a>> {
        if cancelled() {
            return vec![];
        }
        if let Some(advanced) = query::extended(self, &entries, query.trim(), cancelled) {
            return advanced;
        }
        let mut hits: Vec<_> = entries
            .into_iter()
            .map(|entry| Hit {
                entry,
                offset: None,
                score: 0.0,
                scope: String::new(),
                target: String::new(),
                excerpt: None,
            })
            .collect();
        let query = folded(query.trim());
        let terms = terms(&query);
        if terms.is_empty() || hits.is_empty() {
            return hits;
        }
        let mut index = self.0.borrow_mut();
        for hit in &hits {
            if cancelled() {
                return vec![];
            }
            index.entry(hit.entry.id).or_insert_with(|| {
                Document::index(hit.entry, self.1.borrow_mut().remove(&hit.entry.id))
            });
        }
        let n = hits.len() as f64;
        let mean = hits
            .iter()
            .map(|h| index[&h.entry.id].length)
            .sum::<usize>() as f64
            / n;
        let mut frequency_by_doc = Vec::with_capacity(hits.len());
        let phrase = terms.join(" ");
        for term in &terms {
            frequency_by_doc.clear();
            for hit in &mut hits {
                if cancelled() {
                    return vec![];
                }
                let doc = &index[&hit.entry.id];
                let (mut body, position) = frequency(&doc.body, term);
                if entry_needs_supporting_files(hit.entry, body) {
                    body += doc
                        .parts
                        .iter()
                        .map(|p| frequency(&p.folded, term).0)
                        .sum::<f64>();
                }
                if hit.offset.is_none() {
                    hit.offset = position;
                }
                let (title, _) = frequency(&doc.title, term);
                // BM25F length normalization applies only to the body. A
                // short, relevant title still counts on a long document.
                let norm = 0.25 + 0.75 * (doc.length as f64 / mean.max(1.0));
                let tf = 5.0 * title + body / norm;
                frequency_by_doc.push(tf);
            }
            let df = frequency_by_doc.iter().filter(|&&f| f > 0.0).count() as f64;
            if df == 0.0 {
                return Vec::new();
            }
            let idf = (1.0 + (n - df + 0.5) / (df + 0.5)).ln();
            for (hit, &tf) in hits.iter_mut().zip(&frequency_by_doc) {
                if tf > 0.0 {
                    hit.score += idf * (2.2 * tf) / (1.2 + tf);
                } else {
                    hit.score = f64::NEG_INFINITY;
                }
            }
        }
        hits.retain(|h| h.score.is_finite());
        for hit in &mut hits {
            let doc = &index[&hit.entry.id];
            if let Some(p) = doc
                .parts
                .iter()
                .filter(|p| terms.iter().any(|term| p.folded.contains(term)))
                .max_by_key(|p| {
                    terms
                        .iter()
                        .filter(|term| p.folded.contains(term.as_str()))
                        .count()
                })
            {
                hit.scope.clone_from(&p.title);
                hit.target.clone_from(&p.key);
                if let Some(offset) = terms.iter().find_map(|t| p.folded.find(t)) {
                    hit.excerpt = Some(snippet(&p.original, offset));
                }
            }
            if doc.title == phrase {
                hit.score *= 4.0;
            } else if doc.title.starts_with(&phrase) {
                hit.score *= 2.0;
            } else if doc.title.contains(&phrase) {
                hit.score *= 1.5;
            }
            if terms.len() > 1 {
                if let Some(offset) = doc.body.find(&phrase) {
                    hit.offset = Some(offset);
                    hit.score *= 1.25;
                }
            }
        }
        hits.sort_by(|a, b| {
            b.score
                .total_cmp(&a.score)
                .then_with(|| b.entry.modified_at.cmp(&a.entry.modified_at))
                .then_with(|| b.entry.id.cmp(&a.entry.id))
        });
        hits
    }
}

impl Hit<'_> {
    // Map a folded byte offset back to the original text only for visible
    // results. Snippets preserve spelling, case and all original accents.
    pub fn snippet(&self) -> String {
        if let Some(s) = &self.excerpt {
            return format!("{}  ·  {}", self.scope, s);
        }
        let Some(offset) = self.offset else {
            return self.entry.preview();
        };
        snippet(&self.entry.body, offset)
    }
}
fn snippet(body: &str, offset: usize) -> String {
    let position = if body.get(..offset).is_some_and(str::is_ascii) {
        offset
    } else {
        let mut bytes = 0;
        body.char_indices()
            .find_map(|(i, ch)| {
                if bytes >= offset {
                    return Some(i);
                }
                bytes += ch
                    .to_lowercase()
                    .nfd()
                    .filter(|c| !matches!(c, '\u{300}'..='\u{36f}'))
                    .map(char::len_utf8)
                    .sum::<usize>();
                None
            })
            .unwrap_or(body.len())
    };
    let start = body[..position]
        .char_indices()
        .rev()
        .nth(31)
        .map_or(0, |(i, _)| i);
    let tail = &body[start..];
    let end = tail.char_indices().nth(140).map_or(tail.len(), |(i, _)| i);
    let text = tail[..end]
        .replace('\u{fffc}', " [Image] ")
        .split_whitespace()
        .collect::<Vec<_>>()
        .join(" ");
    format!(
        "{}{}{}",
        if start > 0 { "…" } else { "" },
        text,
        if end < tail.len() { "…" } else { "" }
    )
}

struct Part {
    key: String,
    title: String,
    original: String,
    folded: String,
}
fn entry_needs_supporting_files(e: &Entry, body: f64) -> bool {
    e.kind == FileKind::Latex && body == 0.0
}
fn project_parts(e: &Entry, mut previous: OldParts) -> Vec<Part> {
    if e.kind == FileKind::Document || e.rtfd.is_empty() {
        return Vec::new();
    }
    let Ok(data) = serde_json::from_str::<serde_json::Value>(&e.rtfd) else {
        return vec![];
    };
    let mut parts = Vec::new();
    if e.kind == FileKind::Latex {
        if let Some(files) = data["files"].as_object() {
            for (path, value) in files {
                if !["tex", "ltx", "bib", "sty", "cls", "txt"].contains(
                    &path
                        .rsplit('.')
                        .next()
                        .unwrap_or("")
                        .to_ascii_lowercase()
                        .as_str(),
                ) {
                    continue;
                }
                if let Some(original) = value.as_str().and_then(decode_source) {
                    if let Some(old) = previous.remove(path).filter(|p| p.original == original) {
                        parts.push(old);
                        continue;
                    }
                    parts.push(Part {
                        key: path.clone(),
                        title: path.clone(),
                        folded: folded(&original),
                        original,
                    });
                }
            }
        }
    } else {
        fn visit(node: &serde_json::Value, parts: &mut Vec<Part>, previous: &mut OldParts) {
            if let (Some(key), Some(title), Some(body)) = (
                node["id"].as_str(),
                node["title"].as_str(),
                node["body"].as_str(),
            ) {
                if node["asset"].is_null() && node["role"].is_null() {
                    let original = format!("{title}\n{body}");
                    parts.push(
                        previous
                            .remove(key)
                            .filter(|p| p.original == original)
                            .unwrap_or_else(|| Part {
                                key: key.into(),
                                title: title.into(),
                                folded: folded(&original),
                                original,
                            }),
                    );
                }
            }
            if let Some(children) = node["children"].as_array() {
                for c in children {
                    visit(c, parts, previous);
                }
            }
        }
        if let Some(draft) = data["root"]["children"]
            .as_array()
            .and_then(|nodes| nodes.iter().find(|n| n["role"] == "draft"))
        {
            visit(draft, &mut parts, &mut previous);
        }
    }
    parts
}
// Project payloads store standard base64 bytes. Index textual sources only.
// The native editor remains responsible for lossless legacy encoding support.
fn decode_source(data: &str) -> Option<String> {
    let mut out = Vec::with_capacity(data.len() / 4 * 3);
    let (mut acc, mut bits) = (0u32, 0u32);
    for b in data.bytes() {
        let n = match b {
            b'A'..=b'Z' => b - b'A',
            b'a'..=b'z' => b - b'a' + 26,
            b'0'..=b'9' => b - b'0' + 52,
            b'+' => 62,
            b'/' => 63,
            b'=' => break,
            _ => return None,
        };
        acc = acc << 6 | u32::from(n);
        bits += 6;
        if bits >= 8 {
            bits -= 8;
            out.push((acc >> bits) as u8);
        }
    }
    String::from_utf8(out).ok().filter(|s| !s.contains('\0'))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn item(id: u64, title: &str, body: &str) -> Entry {
        let mut entry = Entry::new(id);
        entry.title = title.into();
        entry.body = body.into();
        entry
    }

    #[test]
    fn economical_previews_do_not_replace_requested_full_text_searches() {
        let mut doc = item(1, "Résumé", "fieldwork");
        doc.tags.push("Research log".into());
        let index = SearchIndex::default();
        assert_eq!(SearchIndex::preview_metadata(vec![&doc], "resume").len(), 1);
        assert!(SearchIndex::preview_metadata(vec![&doc], "fieldwork").is_empty());
        assert_eq!(index.rank(vec![&doc], "fieldwork").len(), 1);
        assert!(!index.0.borrow()[&1].body.is_empty());
    }

    #[test]
    fn rank_titles_and_body_but_ignore_legacy_tags() {
        let mut tag = item(2, "Lists", "");
        tag.tags.push("Travel".into());
        let docs = [
            item(4, "Packing list", "travel"),
            item(1, "Travel", ""),
            item(3, "Travel plans", ""),
            tag,
        ];
        let hits = SearchIndex::default().rank(docs.iter().collect(), "travEL");
        assert_eq!(
            hits.iter().map(|hit| hit.entry.id).collect::<Vec<_>>(),
            [1, 3, 4]
        );
    }

    #[test]
    fn phrases_and_diacritics_cover_fields() {
        let mut doc = item(1, "Résumé", "Paid research grant");
        doc.tags = vec!["SPRING 2026".into()];
        let index = SearchIndex::default();
        assert_eq!(
            index.rank(vec![&doc], r#"resume "research grant""#).len(),
            1
        );
        assert!(index.rank(vec![&doc], "#spring").is_empty());
        assert!(index.rank(vec![&doc], "spring").is_empty());
        assert!(index.rank(vec![&doc], "grant AND spring").is_empty());
        assert!(index.rank(vec![&doc], "\"Paid grant\"").is_empty());
        assert!(index.rank(vec![&doc], "paid summer").is_empty());
    }

    #[test]
    fn preserves_non_ascii_context_and_matches_late_in_text() {
        let doc = item(
            1,
            "Notes",
            &format!("{}cafe\u{301} 文字 résumé", "🎨".repeat(190)),
        );
        let index = SearchIndex::default();
        let hits = index.rank(vec![&doc], "resume");
        assert!(hits[0].snippet().contains("文字 résumé"));
        assert!(hits[0].snippet().starts_with('…'));
        assert!(!index.rank(vec![&doc], "CAFÉ").is_empty());
    }

    #[test]
    fn normalized_term_frequency_favors_repeated_relevant_words() {
        let short = item(1, "A", "orchard orchard");
        let long = item(2, "B", &format!("orchard {}", "grass ".repeat(100)));
        let index = SearchIndex::default();
        assert_eq!(index.rank(vec![&long, &short], "orchard")[0].entry.id, 1);
    }

    #[test]
    fn unchanged_sections_reuse_their_indexes_and_queries_can_stop() {
        let mut book = item(1, "Book", "introduction");
        book.kind = FileKind::Manuscript;
        book.rtfd=r#"{"root":{"children":[{"role":"draft","children":[{"id":"a","title":"One","body":"keep"},{"id":"b","title":"Two","body":"old"}]}]}}"#.to_owned();
        let index = SearchIndex::default();
        index.rank(vec![&book], "keep");
        let ptr = index.0.borrow()[&1].parts[0].folded.as_ptr();
        index.invalidate(1);
        book.rtfd = book.rtfd.replace("old", "changed");
        index.rank(vec![&book], "changed");
        assert_eq!(ptr, index.0.borrow()[&1].parts[0].folded.as_ptr());
        assert!(index.0.borrow()[&1].parts[1].folded.contains("changed"));
        let n = std::cell::Cell::new(0);
        let hits = index.rank_until(vec![&book; 100], "keep", &|| {
            n.set(n.get() + 1);
            n.get() > 4
        });
        assert!(hits.is_empty());
        assert_eq!(n.get(), 5);
    }
    #[test]
    fn invalidating_a_document_removes_stale_hits() {
        let mut doc = item(1, "Project", "Before");
        let index = SearchIndex::default();
        assert_eq!(index.rank(vec![&doc], "before").len(), 1);
        doc.body = "After".into();
        index.invalidate(1);
        assert!(index.rank(vec![&doc], "before").is_empty());
        assert_eq!(index.rank(vec![&doc], "after").len(), 1);
    }
}
