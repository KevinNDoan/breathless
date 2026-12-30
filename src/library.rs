//! Atomic, local library operations. A portable archive never grants access
//! to a linked Scrivener package or replaces existing entries on import.
use crate::{
    bl_library_result,
    journal::{Entry, Journal, Section},
    App,
};
use serde_json::{json, Value};
use std::{
    collections::{BTreeSet, HashSet},
    fs, io,
    path::Path,
};

#[derive(serde::Deserialize, serde::Serialize)]
struct Portable {
    format: String,
    entries: Vec<Entry>,
    #[serde(default, skip_serializing_if = "BTreeSet::is_empty")]
    folders: BTreeSet<String>,
}

impl Portable {
    fn decode(bytes: &[u8]) -> io::Result<Self> {
        let result: Self = serde_json::from_slice(bytes).map_err(io::Error::other)?;
        if result.format != "breathless-library-1"
            || result
                .folders
                .iter()
                .any(|f| f.is_empty() || !valid_folder(f))
            || result.entries.iter().any(|e| {
                !valid_folder(&e.folder)
                    || e.organization
                        .aliases
                        .iter()
                        .any(|a| a.is_empty() || !valid_folder(a))
            })
        {
            return Err(io::Error::other(
                "This archive requires a different version of breathless.",
            ));
        }
        Ok(result)
    }
    fn counts(&self) -> Value {
        json!({"files":self.entries.len(),"projects":self.entries.iter().filter(|e|e.kind!=crate::FileKind::Document).count(),
            "versions": self.entries.iter().map(|e|e.history.len()).sum::<usize>(),
            "archives": self.entries.iter().filter(|e|!e.rtfd.is_empty()).count()})
    }
    fn append(self, journal: &mut Journal) -> Option<u64> {
        journal.folders.extend(self.folders);
        let mut first = None;
        for mut original in self.entries {
            let id = journal.create()?;
            original.id = id;
            if !original.is_trashed() {
                first.get_or_insert(id);
            }
            *journal.entries.last_mut()? = original;
        }
        Some(first.unwrap_or(0))
    }
}
/// Preserve a previous process's staging file before the next save can
/// truncate it. Import only changed records from a complete staging file.
/// Leave incomplete bytes available for manual inspection.
pub(crate) fn rescue(directory: &Path, current: &Journal) -> io::Result<()> {
    let path = directory.join("journal.tmp");
    match path.symlink_metadata() {
        Ok(m) if m.is_file() => (),
        Ok(_) => return Ok(()),
        Err(e) if e.kind() == io::ErrorKind::NotFound => return Ok(()),
        Err(e) => return Err(e),
    }
    let recovery = directory.join("Recovery");
    fs::create_dir_all(&recovery)?;
    let name = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos();
    let raw = recovery.join(format!("Interrupted save {name}.partial"));
    let bytes = fs::read(&path)?;
    let mut staged = match serde_json::from_slice::<Journal>(&bytes) {
        Ok(j) if j.supported() => j,
        _ => return fs::rename(path, raw),
    };
    staged.entries.retain(|candidate| {
        current.entry(candidate.id).is_none_or(|existing| {
            serde_json::to_vec(existing).ok() != serde_json::to_vec(candidate).ok()
        })
    });
    if !staged.entries.is_empty() {
        let backup = Portable {
            format: "breathless-library-1".into(),
            entries: staged.entries,
            folders: staged.folders,
        };
        let file = fs::File::create_new(raw.with_extension("breathless"))?;
        serde_json::to_writer(&file, &backup).map_err(io::Error::other)?;
        file.sync_all()?;
    }
    fs::remove_file(path)
}

fn valid_folder(path: &str) -> bool {
    path.is_empty()
        || (path.len() <= 2048
            && path.split('/').all(|s| {
                !s.trim().is_empty() && s != "." && s != ".." && !s.contains(char::is_control)
            }))
}

fn string<'a>(value: &'a Value, key: &str) -> &'a str {
    value[key].as_str().unwrap_or("")
}

fn selection(req: &Value) -> Option<Vec<u64>> {
    req["ids"].as_array()?.iter().map(Value::as_u64).collect()
}

#[path = "organization.rs"]
mod organization;
use organization::{apply_changes, edit_folder, LibraryState};

fn edit(journal: &mut Journal, req: &Value) -> Option<u64> {
    let op = string(req, "action");
    if op == "applyLibraryChanges" {
        return apply_changes(journal, req);
    }
    if matches!(op, "createFolder" | "moveFolder" | "removeFolder") {
        return edit_folder(journal, req);
    }
    let undo_creation = op == "trash" && req["undoCreation"].as_bool() == Some(true);
    if undo_creation || matches!(op, "folder" | "alias" | "unalias") {
        journal.folders = journal.folder_paths();
    }
    let ids = selection(req)?;
    let id = *ids.first()?;
    if ids.iter().copied().collect::<HashSet<_>>().len() != ids.len() {
        return None;
    }
    let value = string(req, "value").trim();
    let event = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos()
        .to_string();
    match op {
        "batchRename" => {
            let names = req["names"].as_array()?;
            if names.len() != ids.len()
                || ids.iter().any(|&i| {
                    journal
                        .entry(i)
                        .is_none_or(|e| e.organization.archived || e.is_trashed())
                })
            {
                return None;
            }
            let mut seen: HashSet<_> = journal
                .entries
                .iter()
                .filter(|e| !e.is_trashed() && !ids.contains(&e.id))
                .map(|e| (e.folder.clone(), e.display_title().to_lowercase()))
                .collect();
            for (id, label) in ids.iter().zip(names) {
                let name = label.as_str()?.trim();
                if name.is_empty()
                    || !seen.insert((journal.entry(*id)?.folder.clone(), name.to_lowercase()))
                {
                    return None;
                }
            }
            for (id, label) in ids.iter().zip(names) {
                let entry = journal.active_mut(*id)?;
                entry.checkpoint(true);
                label.as_str()?.trim().clone_into(&mut entry.title);
                entry.touch();
            }
        }
        "seed" => {
            let key = journal.create()?;
            let e = journal.active_mut(key)?;
            e.title = string(req, "title").to_owned();
            e.body = string(req, "value").to_owned();
            e.rtfd = string(req, "archive").to_owned();
            let folder = string(req, "folder");
            if !valid_folder(folder) {
                return None;
            }
            e.folder = folder.to_owned();
        }
        "planning" => {
            let e = journal.active_mut(id)?;
            let fields = req["fields"].as_object()?;
            if e.organization.archived {
                return None;
            }
            for (k, v) in fields {
                if !matches!(
                    k.as_str(),
                    "scratch"
                        | "brief"
                        | "outline"
                        | "openingA"
                        | "openingB"
                        | "endingA"
                        | "endingB"
                ) {
                    return None;
                }
                let s = v.as_str()?;
                if s.is_empty() {
                    e.organization.planning.remove(k);
                } else {
                    e.organization.planning.insert(k.clone(), s.to_owned());
                }
            }
        }
        "capture" => {
            if value.is_empty() || value.len() > 4_000_000 {
                return None;
            }
            let target = match journal.entry(id) {
                None if id == 0 => journal.create()?,
                Some(e)
                    if e.kind == crate::FileKind::Document
                        && !e.organization.archived
                        && !e.is_trashed()
                        && (e.rtfd.is_empty() || !string(req, "archive").is_empty()) =>
                {
                    id
                }
                _ => return None,
            };
            let e = journal.active_mut(target)?;
            if id == 0 {
                e.title = string(req, "title").to_owned();
                e.organization.inbox = true;
            } else {
                e.checkpoint(true);
            }
            if !e.body.is_empty() {
                e.body.push_str("\n\n");
            }
            e.body.push_str(value);
            if !string(req, "archive").is_empty() {
                e.rtfd = string(req, "archive").to_owned();
            }
            e.touch();
        }
        "series" => {
            let rows = req["items"].as_array()?;
            if rows.is_empty() || rows.len() > 366 || !valid_folder(value) {
                return None;
            }
            let mut first = None;
            for row in rows {
                let key = journal.create()?;
                first.get_or_insert(key);
                let e = journal.active_mut(key)?;
                e.set_date(crate::journal::parse_date(string(row, "date"))?);
                e.title = string(row, "title").to_string();
                e.body = string(row, "body").to_string();
                e.folder = value.to_owned();
            }
            return first;
        }
        "copyVersion" => {
            let old = journal
                .entry(id)?
                .history
                .get(req["index"].as_u64()? as usize)?
                .clone();
            let new = journal.duplicate(id)?;
            let e = journal.active_mut(new)?;
            e.body = old.body;
            e.title = format!("{} (version copy)", old.title);
            e.rtfd = old.rtfd;
            e.tags = old.tags;
            e.set_date(old.date);
            return Some(new);
        }
        "milestone" => {
            let revision = journal
                .active_mut(id)?
                .history
                .get_mut(req["index"].as_u64()? as usize)?;
            revision.milestone = value.to_owned();
        }
        "pin" | "unpin" | "earlier" | "later" => {
            let mut pins = journal
                .entries
                .iter()
                .filter_map(|e| e.pin.map(|rank| (rank, e.id)))
                .collect::<Vec<_>>();
            pins.sort_unstable();
            let mut order = pins.iter().map(|&(_, id)| id).collect::<Vec<_>>();
            for key in ids {
                journal.active_mut(key)?.pin = None;
                let index = order.iter().position(|&i| i == key);
                if let Some(i) = index {
                    order.remove(i);
                }
                let place = match op {
                    "earlier" => index?.saturating_sub(1),
                    "later" => (index? + 1).min(order.len()),
                    "pin" => order.len(),
                    _ => continue,
                };
                order.insert(place, key);
            }
            for (i, key) in order.iter().enumerate() {
                if let Some(e) = journal.active_mut(*key) {
                    e.pin = Some(1 + i as u64);
                }
            }
        }
        _ => {
            for key in ids {
                match op {
                    "favorite" => {
                        let e = journal.active_mut(key)?;
                        e.favorite = !e.favorite;
                    }
                    "rename" | "date" => {
                        let e = journal.active_mut(key)?;
                        if e.organization.archived {
                            return None;
                        }
                        e.checkpoint(true);
                        if op == "rename" {
                            value.clone_into(&mut e.title);
                        } else {
                            e.set_date(crate::journal::parse_date(value)?);
                        }
                        e.touch();
                    }
                    "trash" if journal.trash(key) => {
                        let entry = journal.entries.iter_mut().find(|e| e.id == key)?;
                        entry.organization.trash_event = event.clone();
                        // Undoing file creation must leave its parent empty so the
                        // previous New Folder operation can be undone too. The inverse
                        // captures these paths and puts them back on redo.
                        if undo_creation {
                            entry.folder.clear();
                            entry.organization.aliases.clear();
                        }
                    }
                    "restore" if journal.restore(key) => {}
                    "folder" if valid_folder(value) => {
                        let e = journal.active_mut(key)?;
                        e.folder = value.to_owned();
                        e.organization.inbox = false;
                        e.organization.aliases.retain(|a| a != value);
                    }
                    "archive" | "resume" => {
                        journal.active_mut(key)?.organization.archived = op == "archive";
                    }
                    "description" => {
                        journal.active_mut(key)?.organization.description = value.to_owned();
                    }
                    "inbox" => {
                        journal.active_mut(key)?.organization.inbox = true;
                    }
                    "alias" if valid_folder(value) && !value.is_empty() => {
                        let e = journal.active_mut(key)?;
                        if e.folder != value && !e.organization.aliases.iter().any(|a| a == value) {
                            e.organization.aliases.push(value.to_owned());
                        }
                    }
                    "unalias" => {
                        journal
                            .active_mut(key)?
                            .organization
                            .aliases
                            .retain(|a| a != value);
                    }
                    "initialize" if valid_folder(value) => {
                        let e = journal.active_mut(key)?;
                        e.folder = value.to_owned();
                        e.organization.imported = string(req, "format").into();
                        e.organization.inbox =
                            !e.organization.imported.is_empty() && value.is_empty();
                    }
                    _ => return None,
                }
            }
        }
    }
    Some(0)
}

/// Run the real migration, checked writer and reader under a fresh private
/// directory on the library volume. Never lock or replace the user's store.
fn rehearse(path: &Path, req: &Value) -> io::Result<Value> {
    use crate::journal::Store;
    use std::os::unix::fs::DirBuilderExt;
    let root = path
        .parent()
        .ok_or_else(|| io::Error::other("Missing library path"))?;
    let nonce = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos();
    let dir = root.join(format!(
        ".breathless-rehearsal-{}-{nonce}",
        std::process::id()
    ));
    fs::DirBuilder::new().mode(0o700).create(&dir)?;
    let result = (|| {
        let sample = string(req, "action") == "drill";
        let mut old = 0;
        if !sample && path.try_exists()? {
            old = fs::copy(path, dir.join("journal.json"))?;
        }
        let (store, mut draft) = Store::open(dir.clone())?;
        if sample {
            let mut archive = Portable::decode(&fs::read(string(req, "path"))?)?;
            // Select without replacement. arc4random_uniform is backed by the
            // operating system and avoids bias on small libraries.
            for i in 0..archive.entries.len().min(8) {
                let bound = (archive.entries.len() - i).min(u32::MAX as usize) as u32;
                let pick = i + unsafe { libc::arc4random_uniform(bound) } as usize;
                archive.entries.swap(i, pick);
            }
            archive.entries.truncate(8);
            archive
                .append(&mut draft)
                .ok_or_else(|| io::Error::other("Could not restore this sample"))?;
        }
        store.save(&draft)?;
        drop(store);
        let (store, round_trip) = Store::open(dir.clone())?;
        if serde_json::to_vec(&draft)? != serde_json::to_vec(&round_trip)? {
            return Err(io::Error::other("The restored sample did not round-trip"));
        }
        let mut info = json!({"before":old, "after":fs::metadata(store.path())?.len(), "files":round_trip.entries.len()});
        if sample {
            info["entries"] = serde_json::to_value(&round_trip.entries)?;
        }
        Ok(info)
    })();
    fs::remove_dir_all(dir)?;
    result
}

fn query(journal: &Journal, path: &Path, req: &Value) -> io::Result<Value> {
    let op = string(req, "action");
    let id = req["id"].as_u64().unwrap_or(0);
    let selected = || {
        journal
            .entry(id)
            .ok_or_else(|| io::Error::other("This file is no longer in the library."))
    };
    match op {
        "drill" | "rehearse" => rehearse(path, req),
        "record" => {
            let e = selected()?;
            Ok(
                json!({"title":e.display_title(),"body":e.body,"kind":e.kind,"folder":e.folder,"archive":e.rtfd,"date":e.date(),"organization":e.organization,"created":e.created_at}),
            )
        }
        "catalog" => {
            let files=journal.entries.iter().filter(|e|!e.is_trashed())
                .map(|e|json!({"id":e.id,"title":e.display_title(),"kind":e.kind,"folder":e.folder,"modified":e.modified_at,"created":e.created_at,"date":e.date(),"organization":e.organization.listing(),"size":e.rtfd.len()+e.body.len(),"plain":e.rtfd.is_empty()}))
                .collect::<Vec<_>>();
            Ok(json!({"files":files}))
        }
        "edits" => {
            let item = selected()?;
            Ok(
                json!({"changes":item.history.iter().enumerate().map(|(i,r)|json!({"time":r.captured,"index":i,"body":r.body,"title":r.title})).collect::<Vec<_>>(),"current":item.body,"modified":item.modified_at}),
            )
        }
        "calendar" => {
            let values = journal
                .entries
                .iter()
                .filter(|e| !e.is_trashed())
                .map(|e| {
                    let times = e
                        .history
                        .iter()
                        .map(|r| r.captured)
                        .chain([e.created_at, e.modified_at])
                        .collect::<Vec<_>>();
                    json!({"id":e.id,"title":e.display_title(),"times":times,"folder":e.folder})
                })
                .collect::<Vec<_>>();
            Ok(json!({"dates":values}))
        }
        "duplicates" => {
            let body = string(req, "body");
            let archive = string(req, "archive");
            let kind = &req["kind"];
            let canonical = |raw: &str| {
                let mut data: Value = serde_json::from_str(raw).ok()?;
                match kind.as_str()? {
                    "Latex" => Some(data.get_mut("files")?.take()),
                    "Manuscript" => Some(data.get_mut("root")?.take()),
                    _ => None,
                }
            };
            let normalized = canonical(archive);
            let found = journal.entries.iter().find(|e| {
                !e.is_trashed()
                    && json!(e.kind) == *kind
                    && e.body == body
                    && (e.rtfd == archive
                        || (normalized.is_some() && canonical(&e.rtfd) == normalized))
            });
            if let Some(e) = found {
                return Ok(json!({"id":e.id,"title":e.display_title(),"exact":true}));
            }
            // Different encodings or metadata must never cause silent coalescing.
            let candidate = journal.entries.iter().find(|e| {
                !body.trim().is_empty()
                    && !e.is_trashed()
                    && json!(e.kind) == *kind
                    && e.body == body
            });
            Ok(candidate.map_or(
                json!({}),
                |e| json!({"id":e.id,"title":e.display_title(),"exact":false}),
            ))
        }
        "versionSearch" => {
            let term = string(req, "query").trim().to_lowercase();
            let matches = selected()?
                .history
                .iter()
                .enumerate()
                .filter(|(_, r)| {
                    r.body.to_lowercase().contains(&term)
                        || r.title.to_lowercase().contains(&term)
                        || r.milestone.to_lowercase().contains(&term)
                })
                .map(|(index, _)| index)
                .collect::<Vec<_>>();
            Ok(json!({"matches":matches}))
        }
        "storage" => {
            let mut current = 0;
            let mut history = 0;
            let mut body = 0;
            let mut versions = 0;
            for e in &journal.entries {
                current += e.rtfd.len();
                body += e.body.len();
                for r in &e.history {
                    history += r.rtfd.len() + r.body.len();
                    versions += 1;
                }
            }
            Ok(
                json!({"path":path,"files":journal.entries.len(),"disk":fs::metadata(path).map_or(0,|m|m.len()),"history":history,
                "archives":current,"body":body,"versions":versions}),
            )
        }
        "portable" => {
            let entries = if let Some(ids) = selection(req) {
                ids.iter()
                    .map(|&id| journal.entry(id).cloned())
                    .collect::<Option<Vec<_>>>()
                    .ok_or_else(|| io::Error::other("A selected file disappeared."))?
            } else {
                journal.entries.clone()
            };
            let archive = Portable {
                format: "breathless-library-1".into(),
                entries,
                folders: if req["ids"].is_array() {
                    BTreeSet::new()
                } else {
                    journal.folders.clone()
                },
            };
            serde_json::to_value(archive).map_err(io::Error::other)
        }
        "verify" => {
            let bytes = fs::read(string(req, "path"))?;
            let archive = Portable::decode(&bytes)?;
            let counts = archive.counts();
            let mut temporary = Journal::default();
            archive
                .append(&mut temporary)
                .ok_or_else(|| io::Error::other("The archive could not be restored."))?;
            Ok(counts)
        }
        _ => Err(io::Error::other("Unknown library action.")),
    }
}
// A mask records every failed condition for a single matching file. Prefer
// removing the fewest conditions, then pick the most useful result set.
fn suggest(journal: &Journal, index: &crate::SearchIndex, req: &Value) -> Value {
    let query = string(req, "query");
    let section =
        Section::from_index(req["section"].as_u64().unwrap_or(0)).unwrap_or(Section::Journal);
    let date = crate::journal::parse_date(string(req, "date"));
    let folder = string(req, "folder");
    let special = string(req, "special");
    let entries: Vec<_> = journal
        .entries
        .iter()
        .filter(|e| section == Section::Trash || !e.is_trashed())
        .collect();
    let mut blocked = [0usize; 16];
    for hit in index.rank(entries, query) {
        let e = hit.entry;
        let mut mask = 0;
        if !section.includes(e) {
            mask |= 1;
        }
        if date.is_some_and(|d| d != e.date()) {
            mask |= 2;
        }
        if !e.matches_library_view(folder, special) {
            mask |= 8;
        }
        blocked[mask] += 1;
    }
    if blocked[0] > 0 {
        return json!({});
    }
    if let Some((mask, count)) = blocked
        .iter()
        .enumerate()
        .filter(|(_, n)| **n > 0)
        .min_by_key(|(mask, n)| (mask.count_ones(), std::cmp::Reverse(**n)))
    {
        return json!({"remove":mask,"count":count});
    }
    let term = query
        .trim()
        .trim_matches('"')
        .trim_start_matches('#')
        .trim_matches('"')
        .to_lowercase();
    let mut choices = HashSet::new();
    let mut hints = Vec::new();
    for e in journal
        .in_section(section)
        .into_iter()
        .filter(|e| date.is_none_or(|d| e.date() == d) && e.matches_library_view(folder, special))
    {
        for word in e.title.split_whitespace().chain(e.body.split_whitespace()) {
            let trimmed = word.trim_matches(|c: char| !c.is_alphanumeric());
            if trimmed.is_empty() || trimmed.len() > 80 || choices.len() > 50000 {
                continue;
            }
            let key = trimmed.to_lowercase();
            if !choices.insert(key.clone()) {
                continue;
            }
            if let Some(distance) = nearby(&term, &key) {
                hints.push((distance, trimmed));
            }
        }
    }
    hints.sort_unstable();
    hints.truncate(4);
    json!({"nearby":hints.iter().map(|(_,w)|w).collect::<Vec<_>>()})
}
fn nearby(search: &str, word: &str) -> Option<usize> {
    let needle: Vec<_> = search.chars().collect();
    if needle.len() < 3
        || needle.len() > 48
        || needle.len().abs_diff(word.chars().count()) > 2
        || search == word
    {
        return None;
    }
    let mut row: Vec<_> = (0..=needle.len()).collect();
    for (i, c) in word.chars().enumerate() {
        let mut prev = row[0];
        row[0] = i + 1;
        for (j, &value) in needle.iter().enumerate() {
            let old = row[j + 1];
            row[j + 1] = (old + 1)
                .min(row[j] + 1)
                .min(prev + usize::from(value != c));
            prev = old;
        }
        if row.iter().all(|&d| d > 2) {
            return None;
        }
    }
    row.last()
        .copied()
        .filter(|&d| d <= if needle.len() < 5 { 1 } else { 2 })
}

impl App {
    pub(crate) fn library_query(&self, text: &str) -> bool {
        let Ok(req) = serde_json::from_str::<Value>(text) else {
            return false;
        };
        let response = if string(&req, "action") == "queryCount" {
            let candidates = self
                .journal
                .entries
                .iter()
                .filter(|e| !e.is_trashed())
                .collect();
            Ok(json!({"count":self.search_index.rank(candidates,string(&req,"query")).len()}))
        } else if string(&req, "action") == "suggest" {
            Ok(suggest(&self.journal, &self.search_index, &req))
        } else {
            query(&self.journal, self.store.path(), &req)
        };
        match response {
            Ok(response) => {
                unsafe { bl_library_result(self.ui, response.to_string().as_str().into()) };
                true
            }
            Err(error) => {
                self.present_error(&error);
                false
            }
        }
    }
    pub(crate) fn library_edit(&mut self, text: &str) -> bool {
        let Ok(req) = serde_json::from_str::<Value>(text) else {
            return false;
        };
        let import = if string(&req, "action") == "recover" {
            match fs::read(string(&req, "path")).and_then(|bytes| Portable::decode(&bytes)) {
                Ok(archive) => Some(archive),
                Err(error) => {
                    self.present_error(&error);
                    return false;
                }
            }
        } else {
            None
        };
        let mut opened = 0;
        let mut inverse = Value::Null;
        if !self.commit(|j| {
            let before = LibraryState::capture(j);
            let result = match import {
                Some(archive) => archive.append(j),
                None => edit(j, &req),
            };
            if let Some(id) = result {
                opened = id;
                if !matches!(string(&req, "action"), "initialize" | "recover") {
                    inverse = before.inverse(j);
                }
                true
            } else {
                false
            }
        }) {
            return false;
        }
        if opened != 0 {
            self.section = Section::Journal;
            self.selected = Some(opened);
            self.search.clear();
            self.date = None;
            unsafe { crate::bl_clear_search(self.ui) };
        } else if !self
            .selected_entry()
            .is_some_and(|e| self.section.includes(e))
        {
            self.selected = self.visible_entries().first().map(|e| e.id);
        }
        self.refresh();
        unsafe { bl_library_result(self.ui, inverse.to_string().as_str().into()) };
        if opened != 0 && string(&req, "action") == "copyVersion" {
            unsafe { crate::bl_focus_title(self.ui) };
        }
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn sample() -> Journal {
        let mut j = Journal::default();
        for title in ["Cypress", "Dune", "Harbor"] {
            let id = j.create().unwrap();
            j.active_mut(id).unwrap().title = title.into();
        }
        j
    }
    #[test]
    fn organize_capture_and_recover_without_retitling_originals() {
        let mut j = sample();
        let perform = |j: &mut Journal, req: Value| edit(j, &req).unwrap();
        perform(
            &mut j,
            json!({"action":"initialize","ids":[1],"format":"rtfd","tags":"Blue, blue, White"}),
        );
        let e = j.entry(1).unwrap();
        assert!(e.organization.inbox);
        assert_eq!(e.organization.imported, "rtfd");
        assert!(e.matches_library_view("", "Inbox"));
        assert!(!e.matches_library_view("", "Archived"));
        assert!(e.tags.is_empty());
        perform(
            &mut j,
            json!({"action":"alias","ids":[1],"value":"Poetry/Blue"}),
        );
        perform(
            &mut j,
            json!({"action":"alias","ids":[1],"value":"Poetry/Red"}),
        );
        perform(
            &mut j,
            json!({"action":"folder","ids":[1],"value":"Drafts"}),
        );
        perform(
            &mut j,
            json!({"action":"unalias","ids":[1],"value":"Poetry/Blue"}),
        );
        assert_eq!(j.entry(1).unwrap().organization.aliases, ["Poetry/Red"]);
        assert!(!j.entry(1).unwrap().organization.inbox);
        assert!(j.entry(1).unwrap().matches_library_view("Poetry", ""));
        assert!(!j.entry(1).unwrap().matches_library_view("Poe", ""));
        assert!(edit(
            &mut j,
            &json!({"action":"batchRename","ids":[2],"names":["Harbor"]})
        )
        .is_none());
        assert_eq!(j.entry(2).unwrap().title, "Dune");
        perform(
            &mut j,
            json!({"action":"batchRename","ids":[2,3],"names":["Harbor","Dune"]}),
        );
        perform(&mut j, json!({"action":"trash","ids":[1,2]}));
        let deletion = &j.entry(1).unwrap().organization.trash_event;
        assert!(!deletion.is_empty());
        assert_eq!(deletion, &j.entry(2).unwrap().organization.trash_event);
        perform(&mut j, json!({"action":"restore","ids":[1,2]}));
        perform(
            &mut j,
            json!({"action":"description","ids":[1],"value":"A first draft"}),
        );
        perform(&mut j, json!({"action":"archive","ids":[1]}));
        assert!(edit(
            &mut j,
            &json!({"action":"capture","ids":[1],"value":"interruption"})
        )
        .is_none());
        perform(&mut j, json!({"action":"resume","ids":[1]}));
        perform(
            &mut j,
            json!({"action":"capture","ids":[0],"value":"One","title":"Inbox"}),
        );
        perform(&mut j, json!({"action":"capture","ids":[4],"value":"Two"}));
        assert_eq!(j.entry(4).unwrap().body, "One\n\nTwo");
        assert!(j.entry(4).unwrap().organization.inbox);
        let first = perform(
            &mut j,
            json!({"action":"series","ids":[0],"items":[{"title":"A","date":"2026-05-08"},{"date":"2026-05-11","body":"Monday"}]}),
        );
        assert_eq!(j.entry(first).unwrap().date().to_string(), "2026-05-08");
        assert_eq!(j.entry(first + 1).unwrap().body, "Monday");
        perform(
            &mut j,
            json!({"action":"planning","ids":[1],"fields":{"scratch":"\n first notes \n","brief":"Audience","openingA":"Summer"}}),
        );
        assert_eq!(
            j.entry(1).unwrap().organization.planning["scratch"],
            "\n first notes \n"
        );
        perform(
            &mut j,
            json!({"action":"planning","ids":[1],"fields":{"scratch":""}}),
        );
        assert!(!j
            .entry(1)
            .unwrap()
            .organization
            .planning
            .contains_key("scratch"));
        assert_eq!(
            j.entry(1).unwrap().organization.planning["openingA"],
            "Summer"
        );
        let output = |q: Value| query(&j, Path::new(""), &q).unwrap();
        assert_eq!(
            output(json!({"action":"calendar"}))["dates"]
                .as_array()
                .unwrap()
                .len(),
            6
        );
        assert_eq!(
            output(json!({"action":"record","id":1}))["organization"]["description"],
            "A first draft"
        );
        let archive = output(json!({"action":"portable"}));
        let restored = Portable::decode(&serde_json::to_vec(&archive).unwrap()).unwrap();
        assert_eq!(restored.entries[0].organization.aliases, ["Poetry/Red"]);
    }

    #[test]
    fn semantic_duplicates_keep_distinct_formats_and_projects_separate() {
        let mut j = sample();
        let e = j.active_mut(1).unwrap();
        e.kind = crate::FileKind::Latex;
        e.rtfd = r#"{"files":{"a":"AQ=="},"zoom":5}"#.into();
        e.body = "public text".into();
        for (data, exact) in [
            (r#"{"zoom":6, "files":{"a":"AQ=="}}"#, true),
            (r#"{"files":{"a":"Ag=="}}"#, false),
        ] {
            let hit = query(
                &j,
                Path::new(""),
                &json!({"action":"duplicates","kind":"Latex","body":"public text","archive":data}),
            )
            .unwrap();
            assert_eq!(hit["id"], 1);
            assert_eq!(hit["exact"], exact);
        }
    }

    #[test]
    fn test_restore_uses_a_private_scratch_store() {
        let j = sample();
        let temp = std::env::temp_dir().join(format!("breathless-rehearse-{}", std::process::id()));
        fs::create_dir(&temp).unwrap();
        let original = temp.join("journal.json");
        let bytes = serde_json::to_vec(&j).unwrap();
        fs::write(&original, &bytes).unwrap();
        let report = rehearse(&original, &json!({"action":"rehearse"})).unwrap();
        assert_eq!(report["files"], 3);
        assert!(report["after"].as_u64().unwrap() > 0);
        let backup = temp.join("sample.breathless");
        fs::write(
            &backup,
            serde_json::to_vec(&query(&j, &original, &json!({"action":"portable"})).unwrap())
                .unwrap(),
        )
        .unwrap();
        let result = rehearse(&original, &json!({"action":"drill","path":backup})).unwrap();
        assert_eq!(result["entries"].as_array().unwrap().len(), 3);
        assert!(rehearse(&original, &json!({"action":"drill","path":original})).is_err());
        assert_eq!(fs::read(&original).unwrap(), bytes);
        assert_eq!(fs::read_dir(&temp).unwrap().count(), 2);
        fs::remove_dir_all(temp).unwrap();
    }
    #[test]
    fn search_explains_the_smallest_filter_change() {
        let mut j = sample();
        let index = crate::SearchIndex::default();
        for i in 1..=3 {
            let e = j.active_mut(i).unwrap();
            e.tags = vec!["Travel".into()];
            e.body = "Quiet tide".into();
            e.folder = if i == 1 {
                "Other".into()
            } else {
                "Coast/Harbor".into()
            };
            e.favorite = i == 1;
        }
        let req = json!({"query":"\"quiet tide\"","section":1,"folder":"Coast"});
        assert_eq!(suggest(&j, &index, &req), json!({"remove":1,"count":2}));
        let req = json!({"query":"cypress","section":1,"date":"2001-01-01","folder":"Coast"});
        assert_eq!(suggest(&j, &index, &req), json!({"remove":10,"count":1}));
        assert_eq!(
            suggest(&j, &index, &json!({"query":"\"cyprss\""}))["nearby"][0],
            "Cypress"
        );
    }
    #[test]
    fn archives_are_append_only_and_retain_milestones() {
        let mut j = sample();
        let e = j.active_mut(1).unwrap();
        e.body = "A".into();
        e.rtfd = "rich".into();
        e.checkpoint(true);
        edit(
            &mut j,
            &json!({"action":"milestone","ids":[1],"index":0,"value":"Draft"}),
        )
        .unwrap();
        for i in 0..40 {
            let e = j.active_mut(1).unwrap();
            e.body = i.to_string();
            e.checkpoint(true);
        }
        let archive = query(&j, Path::new(""), &json!({"action":"portable","ids":[1]})).unwrap();
        let data = serde_json::to_vec(&archive).unwrap();
        let copy = Portable::decode(&data).unwrap().append(&mut j).unwrap();
        assert_eq!(copy, 4);
        let restored = &j.entry(4).unwrap().history[0];
        assert_eq!(restored.milestone, "Draft");
        assert_eq!(restored.body, "A");
        assert_eq!(restored.rtfd, "rich");
        assert_eq!(j.entry(1).unwrap().history.len(), 31);
        let duplicate = edit(&mut j, &json!({"action":"copyVersion","ids":[1],"index":0})).unwrap();
        assert_eq!(j.entry(duplicate).unwrap().body, "A");
        assert!(Portable::decode(b"{}").is_err());
    }
    #[test]
    fn bulk_edits_and_navigation_data() {
        let mut j = sample();
        for (action, value) in [
            ("folder", "Book/Part one"),
            ("pin", ""),
            ("trash", ""),
            ("restore", ""),
        ] {
            edit(&mut j, &json!({"action":action,"ids":[1,2],"value":value})).unwrap();
        }
        edit(&mut j, &json!({"action":"earlier","ids":[2]})).unwrap();
        assert_eq!(j.entry(2).unwrap().pin, Some(1));
        assert_eq!(j.entry(1).unwrap().folder, "Book/Part one");
        assert!(j.entry(3).unwrap().tags.is_empty());
        assert!(edit(
            &mut j,
            &json!({"action":"folder","ids":[2],"value":"../evil"})
        )
        .is_none());
        assert_eq!(nearby("cypres", "cypress"), Some(1));
    }
    #[test]
    fn included_files_and_binder_targets_are_searchable() {
        use crate::{FileKind, SearchIndex};
        let mut e = Entry::new(1);
        e.kind = FileKind::Latex;
        e.rtfd =
            json!({"main":"main.tex","files":{"chapter.tex":"Q29hc3Q=","media.bin":"Q29hc3Q="}})
                .to_string();
        let hits = SearchIndex::default().rank(vec![&e], "coast");
        assert_eq!(hits[0].target, "chapter.tex");
        assert!(hits[0].snippet().contains("Coast"));
        e.kind = FileKind::Manuscript;
        e.body = "Port".to_owned();
        e.rtfd=json!({"root":{"children":[{"role":"draft","children":[{"id":"abc","body":"Port","title":"Cape"}]}]}}).to_string();
        let hits = SearchIndex::default().rank(vec![&e], "port");
        assert_eq!(hits[0].target, "abc");
    }
}
