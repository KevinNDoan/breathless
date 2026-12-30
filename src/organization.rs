//! Undo operates on individual metadata fields. A Finder action must never
//! roll back text, attachments, revisions or newer, unrelated user edits.
use super::{string, valid_folder, Entry, Journal};
use serde_json::{json, Value};
use std::collections::{BTreeSet, HashMap};

fn in_folder(path: &str, root: &str) -> bool {
    path == root || path.strip_prefix(root).is_some_and(|s| s.starts_with('/'))
}

pub(super) fn edit_folder(journal: &mut Journal, req: &Value) -> Option<u64> {
    let op = string(req, "action");
    let old = string(req, "old");
    let new = string(req, "value");
    let folders = journal.folder_paths();
    if op != "createFolder" && !folders.contains(old) {
        return None;
    }
    if op == "removeFolder" {
        // Only empty folders can be removed. Trashed files and aliases count.
        if folders.iter().any(|f| f != old && in_folder(f, old))
            || journal
                .entries
                .iter()
                .any(|e| e.folder == old || e.organization.aliases.iter().any(|a| a == old))
        {
            return None;
        }
        journal.folders = folders;
        journal.folders.remove(old);
        return Some(0);
    }
    if new.is_empty()
        || !valid_folder(new)
        || folders.contains(new)
        || (op == "moveFolder" && in_folder(new, old))
    {
        return None;
    }
    let update = |name: &mut String| -> Option<()> {
        if op == "moveFolder" && in_folder(name, old) {
            name.replace_range(..old.len(), new);
            if !valid_folder(name) {
                return None;
            }
        }
        Some(())
    };
    journal.folders.clear();
    for mut folder in folders {
        update(&mut folder)?;
        journal.folders.insert(folder);
    }
    journal.folders.insert(new.to_owned());
    if op == "moveFolder" {
        for entry in &mut journal.entries {
            update(&mut entry.folder)?;
            for alias in &mut entry.organization.aliases {
                update(alias)?;
            }
        }
    }
    if op == "createFolder" {
        if let Some(ids) = req["ids"].as_array() {
            // "Move to new folder" is one atomic write and one undo group.
            return super::edit(journal, &json!({"action":"folder","ids":ids,"value":new}));
        }
    }
    Some(0)
}

// The same list defines both capture and replay. Only successful edits
// returning at least one changed field get an undo item. A stale operation
// aborts the entire transaction instead of silently replacing newer work.
macro_rules! metadata {
    ($($name:ident: $ty:ty => $($field:ident).+),+ $(,)?) => {
        struct Metadata { $( $name: $ty, )+ }
        impl Metadata {
            fn capture(e: &Entry) -> Self {
                Self { $( $name: e.$($field).+.clone(), )+ }
            }
            fn changes(self, e: &Entry, out: &mut Vec<Value>) {
                $( if self.$name != e.$($field).+ {
                    out.push(json!([e.id, stringify!($name), e.$($field).+, self.$name]));
                } )+
            }
            fn apply(e: &mut Entry, patch: &Value) -> Option<()> {
                match patch[1].as_str()? {
                    $( stringify!($name) => {
                        if json!(e.$($field).+) != patch[2] { return None; }
                        e.$($field).+ = serde_json::from_value::<$ty>(patch[3].clone()).ok()?;
                    } )+
                    _ => return None,
                }
                Some(())
            }
        }
    }
}
metadata! {
    pin: Option<u64> => pin,
    folder: String => folder,
    title: String => title,
    date: Option<chrono::NaiveDate> => date,
    favorite: bool => favorite,
    trash: Option<u64> => trashed_at,
    event: String => organization.trash_event,
    aliases: Vec<String> => organization.aliases,
    inbox: bool => organization.inbox,
    archived: bool => organization.archived,
    description: String => organization.description,
}

pub(super) struct LibraryState {
    folders: BTreeSet<String>,
    entries: HashMap<u64, Metadata>,
}
impl LibraryState {
    pub(super) fn capture(journal: &Journal) -> Self {
        Self {
            folders: journal.folder_paths(),
            entries: journal
                .entries
                .iter()
                .map(|e| (e.id, Metadata::capture(e)))
                .collect(),
        }
    }
    pub(super) fn inverse(mut self, journal: &Journal) -> Value {
        let mut changes = vec![];
        for entry in &journal.entries {
            if let Some(before) = self.entries.remove(&entry.id) {
                before.changes(entry, &mut changes);
            }
        }
        let after = journal.folder_paths();
        if changes.is_empty() && after == self.folders {
            return Value::Null;
        }
        json!({"action":"applyLibraryChanges", "changes":changes,
            "add":self.folders.difference(&after).collect::<Vec<_>>(),
            "remove":after.difference(&self.folders).collect::<Vec<_>>()})
    }
}

pub(super) fn apply_changes(journal: &mut Journal, req: &Value) -> Option<u64> {
    journal.folders = journal.folder_paths();
    for patch in req["changes"].as_array()? {
        let id = patch[0].as_u64()?;
        let i = journal.entries.binary_search_by_key(&id, |e| e.id).ok()?;
        let e = &mut journal.entries[i];
        Metadata::apply(e, patch)?;
        if !valid_folder(&e.folder)
            || e.organization
                .aliases
                .iter()
                .any(|s| s.is_empty() || !valid_folder(s))
        {
            return None;
        }
    }
    for path in req["remove"].as_array()? {
        if !journal.folders.remove(path.as_str()?) {
            return None;
        }
    }
    for path in req["add"].as_array()? {
        let s = path.as_str()?;
        if s.is_empty() || !valid_folder(s) || !journal.folders.insert(s.to_owned()) {
            return None;
        }
    }
    // An independent new document inside a folder must never disappear
    // when an earlier create/move is undone.
    if !req["remove"].as_array()?.is_empty() && journal.folders != journal.folder_paths() {
        return None;
    }
    Some(0)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::library::{edit, query, Portable};
    use std::path::Path;

    fn library() -> Journal {
        let mut j = Journal::default();
        for name in ["Cypress", "Dune", "Harbor"] {
            let id = j.create().unwrap();
            j.active_mut(id).unwrap().title = name.into();
        }
        j
    }

    // Exercise the same capture / atomic edit / inverse cycle as App::library_edit.
    fn perform(j: &mut Journal, request: Value) -> Value {
        let mut updated = j.clone();
        let before = LibraryState::capture(j);
        edit(&mut updated, &request).unwrap();
        let inverse = before.inverse(&updated);
        *j = updated;
        inverse
    }

    #[test]
    fn undo_a_new_file_then_its_folder_and_redo_both() {
        let mut j = library();
        let undo_folder = perform(&mut j, json!({"action":"createFolder","value":"Part one"}));
        let id = j.create().unwrap();
        j.active_mut(id).unwrap().body = "Edited after creation".into();
        perform(
            &mut j,
            json!({"action":"initialize","ids":[id],"value":"Part one"}),
        );
        let redo_file = perform(
            &mut j,
            json!({"action":"trash","ids":[id],"undoCreation":true}),
        );
        let redo_folder = perform(&mut j, undo_folder);
        assert!(!j.folder_paths().contains("Part one"));
        assert!(j.entry(id).unwrap().is_trashed());
        perform(&mut j, redo_folder);
        perform(&mut j, redo_file);
        let file = j.active_mut(id).unwrap();
        assert_eq!(file.folder, "Part one");
        assert_eq!(file.body, "Edited after creation");
    }

    #[test]
    fn undo_redo_reordering_pins_preserves_edits_and_handles_noops() {
        let mut j = library();
        perform(&mut j, json!({"action":"pin","ids":[1,2,3]}));
        let undo = perform(&mut j, json!({"action":"earlier","ids":[2]}));
        assert_eq!(j.entry(2).unwrap().pin, Some(1));
        j.active_mut(2).unwrap().body = "This must survive undo.".into();
        j.active_mut(2).unwrap().favorite = true;
        assert!(!undo.to_string().contains("body"));
        let redo = perform(&mut j, undo);
        assert_eq!(j.entry(1).unwrap().pin, Some(1));
        assert_eq!(j.entry(2).unwrap().pin, Some(2));
        assert!(j.entry(2).unwrap().favorite);
        assert_eq!(j.entry(2).unwrap().body, "This must survive undo.");
        perform(&mut j, redo);
        assert_eq!(j.entry(2).unwrap().pin, Some(1));
        assert_eq!(j.entry(1).unwrap().pin, Some(2));
        assert!(perform(&mut j, json!({"action":"earlier","ids":[2]})).is_null());
        let unpin = perform(&mut j, json!({"action":"unpin","ids":[2]}));
        assert_eq!(j.entry(3).unwrap().pin, Some(2));
        perform(&mut j, unpin);
        assert_eq!(j.entry(3).unwrap().pin, Some(3));
    }

    #[test]
    fn nested_folders_round_trip_through_relaunch_backup_and_undo() {
        let mut j = library();
        j.active_mut(1).unwrap().folder = "Book/Part 1".into();
        j.active_mut(2)
            .unwrap()
            .organization
            .aliases
            .push("Book/Notes".into());
        j.active_mut(3).unwrap().folder = "Books".into();
        j.trash(1);
        perform(
            &mut j,
            json!({"action":"createFolder","value":"Book/Empty"}),
        );
        let undo = perform(
            &mut j,
            json!({"action":"moveFolder","old":"Book","value":"Drafts/Book"}),
        );
        assert_eq!(j.entry(1).unwrap().folder, "Drafts/Book/Part 1");
        assert_eq!(
            j.entry(2).unwrap().organization.aliases,
            ["Drafts/Book/Notes"]
        );
        assert_eq!(j.entry(3).unwrap().folder, "Books");
        let saved = serde_json::to_vec(&j).unwrap();
        let mut reopened: Journal = serde_json::from_slice(&saved).unwrap();
        assert!(reopened.folder_paths().contains("Drafts/Book/Empty"));
        let serialized = query(&j, Path::new(""), &json!({"action":"portable"})).unwrap();
        let portable = Portable::decode(&serde_json::to_vec(&serialized).unwrap()).unwrap();
        let mut imported = Journal::default();
        portable.append(&mut imported).unwrap();
        assert_eq!(imported.folder_paths(), j.folder_paths());
        let redo = perform(&mut reopened, undo);
        assert_eq!(reopened.entry(1).unwrap().folder, "Book/Part 1");
        assert_eq!(
            reopened.entry(2).unwrap().organization.aliases,
            ["Book/Notes"]
        );
        assert!(reopened.folder_paths().contains("Book/Empty"));
        perform(&mut reopened, redo);
        assert_eq!(reopened.folder_paths(), j.folder_paths());
        for req in [
            json!({"action":"createFolder","value":"Drafts"}),
            json!({"action":"createFolder","value":"../Book"}),
            json!({"action":"moveFolder","old":"Drafts","value":"Drafts/Book/Cycle"}),
            json!({"action":"moveFolder","old":"Books","value":"Drafts/Book"}),
            json!({"action":"removeFolder","old":"Drafts/Book/Part 1"}),
            json!({"action":"removeFolder","old":"Drafts/Book/Notes"}),
            json!({"action":"removeFolder","old":"Drafts"}),
        ] {
            assert_eq!(edit(&mut j.clone(), &req), None);
        }
        let restore = perform(
            &mut j,
            json!({"action":"removeFolder","old":"Drafts/Book/Empty"}),
        );
        assert!(!j.folder_paths().contains("Drafts/Book/Empty"));
        perform(&mut j, restore);
        assert!(j.folder_paths().contains("Drafts/Book/Empty"));
    }

    #[test]
    fn bulk_moves_trash_and_recovery_are_atomic_and_reversible() {
        let mut j = library();
        let undo = perform(
            &mut j,
            json!({"action":"createFolder","value":"Book","ids":[2,3]}),
        );
        assert_eq!(j.entry(3).unwrap().folder, "Book");
        let redo = perform(&mut j, undo);
        assert!(j.folder_paths().is_empty());
        assert!(j.entry(2).unwrap().folder.is_empty());
        perform(&mut j, redo);
        let undo = perform(&mut j, json!({"action":"trash","ids":[2,3]}));
        let event = j.entry(3).unwrap().organization.trash_event.clone();
        assert!(j.entry(2).unwrap().is_trashed());
        let redo = perform(&mut j, undo);
        assert!(!j.entry(2).unwrap().is_trashed());
        perform(&mut j, redo);
        assert_eq!(j.entry(2).unwrap().organization.trash_event, event);
        perform(&mut j, json!({"action":"restore","ids":[2,3]}));
        perform(&mut j, json!({"action":"folder","ids":[2,3],"value":""}));
        assert!(
            j.folder_paths().contains("Book"),
            "Moving the last file leaves an empty folder"
        );
    }

    #[test]
    fn stale_rename_fails_without_leaking_content_into_undo() {
        let mut j = library();
        j.active_mut(1).unwrap().rtfd = "private archive".into();
        let undo = perform(
            &mut j,
            json!({"action":"rename","ids":[1],"value":"Revised"}),
        );
        assert!(!undo.to_string().contains("private archive"));
        j.active_mut(1).unwrap().title = "Editor's newer title".into();
        assert!(edit(&mut j.clone(), &undo).is_none());
        for command in [
            json!({"action":"favorite","ids":[1]}),
            json!({"action":"date","ids":[1],"value":"2020-01-01"}),
            json!({"action":"description","ids":[1],"value":"story"}),
            json!({"action":"alias","ids":[1],"value":"Draft"}),
            json!({"action":"archive","ids":[1]}),
            json!({"action":"inbox","ids":[2]}),
        ] {
            let undo = perform(&mut j, command);
            assert!(!undo.is_null());
            let redo = perform(&mut j, undo);
            assert!(!redo.is_null());
            perform(&mut j, redo);
        }
    }
}
