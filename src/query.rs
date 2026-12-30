//! Extended library search. Simple queries still take the existing BM25F path.
//! Parenthesized editor groups are rendered into the same syntax as hand-typed searches.
use super::{folded, frequency, Document, Hit, SearchIndex};
use crate::journal::{parse_date, Entry};
use std::collections::HashMap;

#[derive(Debug)]
enum Clause {
    Any(Vec<Clause>),
    All(Vec<Clause>),
    Not(Box<Clause>),
    Term(String),
    Near(String, usize, String),
}
fn tokens(q: &str) -> Vec<String> {
    let mut out = Vec::new();
    let mut item = String::new();
    let mut quoted = false;
    for c in q.chars().chain([' ']) {
        if c == '"' {
            quoted = !quoted;
            item.push(c);
        } else if !quoted && (c.is_whitespace() || matches!(c, '(' | ')')) {
            if !item.is_empty() {
                out.push(std::mem::take(&mut item));
            }
            if matches!(c, '(' | ')') {
                out.push(c.to_string());
            }
        } else {
            item.push(c);
        }
    }
    if !item.is_empty() {
        out.push(item);
    }
    out
}
fn parse(input: &mut &[String], depth: usize) -> Option<Clause> {
    if depth > 16 {
        return None;
    }
    let mut any = Vec::new();
    let mut all = Vec::new();
    while let Some((token, left)) = input.split_first() {
        if token == ")" {
            break;
        }
        *input = left;
        if token == "OR" || token == "|" {
            if all.is_empty() {
                return None;
            }
            any.push(Clause::All(std::mem::take(&mut all)));
            continue;
        }
        if token == "AND" {
            continue;
        }
        let negative =
            token.starts_with('-') && (token.len() > 1 || left.first().is_some_and(|s| s == "("));
        let term = if negative { &token[1..] } else { token };
        let result = if term == "(" || (term.is_empty() && left.first().is_some_and(|s| s == "(")) {
            if term.is_empty() {
                *input = &left[1..];
            }
            let expr = parse(input, depth + 1)?;
            if input.first()? != ")" {
                return None;
            }
            *input = &input[1..];
            expr
        } else if let Some(n) = input.first().and_then(|s| s.strip_prefix("NEAR/")) {
            let span = n.parse::<usize>().ok()?.clamp(1, 200);
            let b = input.get(1)?;
            if b == ")" || b == "(" {
                return None;
            }
            let result = Clause::Near(
                folded(term.trim_matches('"')),
                span,
                folded(b.trim_matches('"')),
            );
            *input = &input[2..];
            result
        } else {
            Clause::Term(folded(term.trim_matches('"')).replace('"', ""))
        };
        all.push(if negative {
            Clause::Not(Box::new(result))
        } else {
            result
        });
    }
    if all.is_empty() {
        return None;
    }
    any.push(Clause::All(all));
    Some(Clause::Any(any))
}
fn near_in(body: &str, a: &str, b: &str, distance: usize) -> Option<usize> {
    if a.is_empty() || b.is_empty() {
        return None;
    }
    let mut sa = None;
    let mut sb = None;
    let mut off = 0;
    let mut sent = 0usize;
    for line in body.split_inclusive(['.', '?', '!', '\n', '。', '！', '？']) {
        if let Some(i) = frequency(line, a).1 {
            sa = Some((sent, off + i));
        }
        if let Some(i) = frequency(line, b).1 {
            sb = Some((sent, off + i));
        }
        if let (Some((x, i)), Some((y, j))) = (sa, sb) {
            if x.abs_diff(y) < distance && i != j {
                return Some(i.min(j));
            }
        }
        if line.chars().any(char::is_alphanumeric) {
            sent += 1;
        }
        off += line.len();
    }
    None
}
#[derive(Default)]
struct Found {
    score: f64,
    at: Option<usize>,
    part: Option<(usize, usize)>,
}
impl Clause {
    fn evaluate(&self, d: &Document, e: &Entry) -> Option<Found> {
        match self {
            Self::All(rows) => {
                let mut result = Found::default();
                for r in rows {
                    let f = r.evaluate(d, e)?;
                    result.score += f.score;
                    result.at = result.at.or(f.at);
                    result.part = result.part.or(f.part);
                }
                Some(result)
            }
            Self::Any(rows) => rows
                .iter()
                .filter_map(|r| r.evaluate(d, e))
                .max_by(|a, b| a.score.total_cmp(&b.score)),
            Self::Not(row) => row.evaluate(d, e).is_none().then(Found::default),
            Self::Near(a, n, b) => {
                if let Some((index, at)) = d
                    .parts
                    .iter()
                    .enumerate()
                    .find_map(|(i, p)| near_in(&p.folded, a, b, *n).map(|a| (i, a)))
                {
                    return Some(Found {
                        score: 6.,
                        part: Some((index, at)),
                        ..Found::default()
                    });
                }
                near_in(&d.body, a, b, *n).map(|at| Found {
                    score: 6.,
                    at: Some(at),
                    ..Found::default()
                })
            }
            Self::Term(t) => {
                if let Some(date) = t.strip_prefix("from:") {
                    return (e.date() >= parse_date(date)?).then(Found::default);
                }
                if let Some(date) = t.strip_prefix("through:") {
                    return (e.date() <= parse_date(date)?).then(Found::default);
                }
                if let Some(title) = t.strip_prefix("title:") {
                    return d.title.contains(title).then(|| Found {
                        score: 5.,
                        ..Found::default()
                    });
                }
                if let Some(folder) = t.strip_prefix("folder:") {
                    return std::iter::once(&e.folder)
                        .chain(&e.organization.aliases)
                        .any(|f| folded(f) == folder)
                        .then(Found::default);
                }
                if t.is_empty() {
                    return None;
                }
                let mut f = Found::default();
                let (freq, at) = frequency(&d.body, t);
                f.at = at;
                f.score = (freq + 1.).ln() + 5. * frequency(&d.title, t).0;
                f.part = d
                    .parts
                    .iter()
                    .enumerate()
                    .find_map(|(i, p)| p.folded.find(t).map(|a| (i, a)));
                if f.part.is_some() && f.at.is_none() {
                    f.score += 1.;
                }
                (f.score > 0.).then_some(f)
            }
        }
    }
}
pub(super) fn extended<'a>(
    index: &SearchIndex,
    entries: &[&'a Entry],
    query: &str,
    cancelled: &dyn Fn() -> bool,
) -> Option<Vec<Hit<'a>>> {
    if !query.contains(" OR ")
        && !query.contains(" AND ")
        && !query.contains(" | ")
        && !query.contains("NEAR/")
        && !query.contains("from:")
        && !query.contains("through:")
        && !query.contains("title:")
        && !query.contains("folder:")
        && !query
            .split_whitespace()
            .any(|s| s.starts_with('-') && s.len() > 1)
    {
        return None;
    }
    let parts = tokens(query);
    if parts.len() > 512 {
        return Some(Vec::new());
    }
    let mut input = parts.as_slice();
    let rule = parse(&mut input, 0)?;
    if !input.is_empty() {
        return None;
    }
    let mut docs = index.0.borrow_mut();
    let docs: &mut HashMap<u64, Document> = &mut docs;
    let mut hits = Vec::new();
    for &entry in entries {
        if cancelled() {
            return Some(Vec::new());
        }
        let d = docs
            .entry(entry.id)
            .or_insert_with(|| Document::index(entry, index.1.borrow_mut().remove(&entry.id)));
        if let Some(found) = rule.evaluate(d, entry) {
            let mut hit = Hit {
                entry,
                offset: found.at,
                score: found.score,
                scope: String::new(),
                target: String::new(),
                excerpt: None,
            };
            if let Some((i, at)) = found.part {
                let p = &d.parts[i];
                hit.scope.clone_from(&p.title);
                hit.target.clone_from(&p.key);
                hit.excerpt = Some(super::snippet(&p.original, at));
            }
            hits.push(hit);
        }
    }
    hits.sort_by(|a, b| {
        b.score
            .total_cmp(&a.score)
            .then_with(|| b.entry.modified_at.cmp(&a.entry.modified_at))
    });
    Some(hits)
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn nested_groups_exclusions_and_inclusive_dates() {
        let mut a = Entry::new(1);
        a.body = "Blue wave. A low tide!".to_owned();
        a.title = "Harbor".to_owned();
        a.set_date(parse_date("2025-01-05").unwrap());
        let mut b = Entry::new(2);
        b.title = "Deep blue".into();
        b.body = "High tide".into();
        b.set_date(parse_date("2025-02-16").unwrap());
        let i = SearchIndex::default();
        for (q, expected) in [
            (r#"("blue wave" OR "high tide") -"low tide""#, vec![2]),
            (r#"title:Harbor OR (title:"deep blue" AND -high)"#, vec![1]),
            ("from:2025-01-05 through:2025-01-05", vec![1]),
            (
                r#"("blue wave" OR "high tide") -("deep blue" OR zebra)"#,
                vec![1],
            ),
            ("blue NEAR/1 tide", vec![]),
            ("tide NEAR/2 blue", vec![1]),
            ("blue NEAR/2 tide", vec![1]),
            ("-blue", vec![]),
            ("-high", vec![1]),
        ] {
            assert_eq!(
                i.rank(vec![&a, &b], q)
                    .iter()
                    .map(|h| h.entry.id)
                    .collect::<Vec<_>>(),
                expected,
                "{q}"
            );
        }
    }
}
