mod journal;
mod library;
mod preview;
mod search;

use search::{Hit, SearchIndex};

use chrono::NaiveDate;
use journal::{parse_date, Entry, FileKind, Journal, Section, Store};
use std::{ffi::c_void, io, slice, str};

#[repr(C)]
#[derive(Clone, Copy)]
struct Text {
    data: *const u8,
    len: usize,
}

impl From<&str> for Text {
    fn from(value: &str) -> Self {
        Self {
            data: value.as_ptr(),
            len: value.len(),
        }
    }
}

#[repr(u32)]
#[allow(dead_code)] // The application bridge supplies these discriminants.
enum Action {
    Ready,
    Create,
    Select,
    Save,
    Flush,
    WriteTitle,
    WriteBody,
    Search,
    SetSection,
    Rename,
    Duplicate,
    ToggleFavorite,
    SetTags,
    SetDate,
    FilterTag,
    FilterDate,
    ClearFilters,
    MoveToTrash,
    Restore,
    Purge,
    EmptyTrash,
    Export,
    WriteRichText,
    ListVersions,
    PreviewVersion,
    RestoreVersion,
    ImportDocument,
    PreviewSearch,
    LibraryQuery,
    LibraryEdit,
}

#[repr(u32)]
enum Status {
    Saved,
    Saving,
    SaveFailed,
}

extern "C" {
    fn bl_run(context: *mut c_void);
    fn bl_startup_error(detail: Text);
    fn bl_present_error(ui: *mut c_void, detail: Text);
    fn bl_library_result(ui: *mut c_void, result: Text);
    fn bl_clear_search(ui: *mut c_void);
    fn bl_focus_title(ui: *mut c_void);
    fn bl_filters(
        ui: *mut c_void,
        section: Section,
        date: Text,
        tag: Text,
        tags: Text,
        counts: Text,
    );
    fn bl_list_begin(ui: *mut c_void);
    fn bl_list_add(
        ui: *mut c_void,
        entry: u64,
        date: Text,
        title: Text,
        preview: Text,
        tags: Text,
        favorite: bool,
        kind: FileKind,
        modified: u64,
        folder: Text,
        pin: u64,
        bytes: u64,
        words: u64,
        scope: Text,
        target: Text,
        metadata: Text,
    );
    fn bl_list_end(ui: *mut c_void, selected: u64, has_entries: bool);
    fn bl_editor(
        ui: *mut c_void,
        entry: u64,
        date: Text,
        title: Text,
        body: Text,
        rtfd: Text,
        tags: Text,
        favorite: bool,
        trashed: bool,
        kind: FileKind,
        archived: bool,
    );
    fn bl_status(
        ui: *mut c_void,
        status: Status,
        words: usize,
        detail: Text,
        path: Text,
        verified: f64,
        pending: u32,
    );
    fn bl_version(ui: *mut c_void, index: u64, captured: u64, title: Text, milestone: Text);
    fn bl_version_content(
        ui: *mut c_void,
        title: Text,
        date: Text,
        tags: Text,
        body: Text,
        rtfd: Text,
    );
    fn bl_write_export(ui: *mut c_void, markdown: Text) -> bool;
}

#[derive(serde::Deserialize)]
struct ImportedDocument {
    title: String,
    body: String,
    archive: String,
    kind: FileKind,
}

struct App {
    store: Store,
    journal: Journal,
    ui: *mut c_void,
    section: Section,
    selected: Option<u64>,
    search: String,
    search_index: SearchIndex,
    date: Option<NaiveDate>,
    pending: u32,
    start_checkpoint: bool,
}

impl App {
    fn handle(&mut self, action: Action, id: u64, text: &str) -> bool {
        match action {
            Action::Ready => self.refresh(),
            Action::LibraryQuery => return self.library_query(text),
            Action::LibraryEdit => return self.library_edit(text),
            Action::Create => return self.insert_entry(None, None),
            Action::Duplicate => return self.insert_entry(Some(id), None),
            Action::ImportDocument => {
                let Ok(imported) = serde_json::from_str::<ImportedDocument>(text) else {
                    return false;
                };
                return self.insert_entry(None, Some(imported));
            }
            Action::Select => return self.select(id),
            Action::Save => return self.save_before_navigation(),
            Action::Flush => return self.flush().is_ok(),
            Action::WriteTitle | Action::WriteBody | Action::WriteRichText => {
                return self.write(action, id, text)
            }
            Action::PreviewSearch => {
                // A preview is a read-only operation. In particular it never
                // loads an unrelated document just because a user typed a key.
                let hits = if id == 1 {
                    SearchIndex::preview_metadata(self.search_candidates(), text)
                } else {
                    self.ranked_entries(text)
                };
                self.emit_list(hits.into_iter().take(5));
            }
            Action::Search => {
                text.trim().clone_into(&mut self.search);
                let hits = self.ranked_entries(&self.search);
                let selected = hits.first().map(|h| h.entry.id);
                self.emit_list_with_selection(hits.into_iter(), selected);
                if selected != self.selected {
                    self.selected = selected;
                    self.render_editor();
                }
            }
            Action::SetSection => {
                let Some(section) = Section::from_index(id) else {
                    return false;
                };
                if !self.save_before_navigation() {
                    self.render_entries();
                    return false;
                }
                if section != self.section || !self.search.is_empty() {
                    self.search.clear();
                    unsafe { bl_clear_search(self.ui) };
                    self.section = section;
                    self.date = None;
                    self.selected = self.visible_entries().first().map(|entry| entry.id);
                    self.refresh();
                }
            }
            Action::Rename => {
                return self.edit(id, |entry| text.trim().clone_into(&mut entry.title));
            }
            Action::ToggleFavorite => {
                return self.reorganize(|journal| {
                    let Some(entry) = journal.active_mut(id) else {
                        return false;
                    };
                    entry.favorite = !entry.favorite;
                    true
                });
            }
            // Reserved ABI values. Old tag data stays in stored records only.
            Action::SetTags | Action::FilterTag => return false,
            Action::SetDate => {
                let Some(date) = parse_date(text) else {
                    return false;
                };
                return self.edit(id, |entry| entry.set_date(date));
            }
            Action::FilterDate | Action::ClearFilters => {
                if !self.save_before_navigation() {
                    return false;
                }
                self.date = if matches!(action, Action::FilterDate) {
                    parse_date(text)
                } else {
                    None
                };
                let visible = self.visible_entries();
                if !visible.iter().any(|entry| Some(entry.id) == self.selected) {
                    self.selected = visible.first().map(|entry| entry.id);
                }
                self.refresh();
            }
            Action::MoveToTrash => return self.reorganize(|journal| journal.trash(id)),
            Action::Restore => return self.reorganize(|journal| journal.restore(id)),
            Action::Purge => return self.reorganize(|journal| journal.purge(id)),
            Action::EmptyTrash => return self.reorganize(Journal::empty_trash),
            Action::ListVersions => {
                if !self.save_before_navigation() {
                    return false;
                }
                let Some(entry) = self.selected_entry() else {
                    return false;
                };
                for (index, revision) in entry.history.iter().enumerate().rev() {
                    unsafe {
                        bl_version(
                            self.ui,
                            index as u64,
                            revision.captured,
                            revision.title.as_str().into(),
                            revision.milestone.as_str().into(),
                        )
                    };
                }
            }
            Action::PreviewVersion => {
                let Some(old) = self
                    .selected_entry()
                    .and_then(|entry| entry.history.get(id as usize))
                else {
                    return false;
                };
                unsafe {
                    bl_version_content(
                        self.ui,
                        old.title.as_str().into(),
                        old.date.to_string().as_str().into(),
                        "".into(),
                        old.body.as_str().into(),
                        old.rtfd.as_str().into(),
                    )
                };
            }
            Action::RestoreVersion => {
                let Some(entry_id) = self.selected else {
                    return false;
                };
                return self.reorganize(|journal| {
                    journal
                        .active_mut(entry_id)
                        .is_some_and(|entry| entry.restore_revision(id as usize))
                });
            }
            Action::Export => {
                let markdown = if id == 0 {
                    self.journal.markdown()
                } else {
                    let Some(entry) = self.journal.entry(id) else {
                        return false;
                    };
                    entry.markdown("#")
                };
                return unsafe { bl_write_export(self.ui, markdown.as_str().into()) };
            }
        }
        true
    }

    fn selected_entry(&self) -> Option<&Entry> {
        self.journal.entry(self.selected?)
    }

    fn search_candidates(&self) -> Vec<&Entry> {
        self.journal
            .in_section(self.section)
            .into_iter()
            .filter(|entry| self.date.is_none_or(|date| entry.date() == date))
            .collect()
    }

    fn ranked_entries(&self, query: &str) -> Vec<Hit<'_>> {
        self.search_index.rank(self.search_candidates(), query)
    }

    fn visible_entries(&self) -> Vec<&Entry> {
        self.ranked_entries(&self.search)
            .into_iter()
            .map(|hit| hit.entry)
            .collect()
    }

    fn select(&mut self, id: u64) -> bool {
        if self.selected == Some(id) {
            return true;
        }
        if !self
            .journal
            .entry(id)
            .is_some_and(|entry| self.section.includes(entry))
        {
            return false;
        }
        if !self.save_before_navigation() {
            self.render_entries();
            return false;
        }
        self.selected = Some(id);
        self.render_editor();
        true
    }

    fn write(&mut self, action: Action, id: u64, value: &str) -> bool {
        if self.selected != Some(id) {
            return false;
        }
        let Some(entry) = self.journal.active_mut(id) else {
            return false;
        };
        if entry.organization.archived {
            return false;
        }
        // The native editor sends the plain body immediately, then its
        // archive just before saving. Never snapshot a half-updated pair.
        if self.pending == 0 && !matches!(action, Action::WriteRichText) {
            entry.checkpoint(self.start_checkpoint);
            self.start_checkpoint = false;
        }
        match action {
            Action::WriteTitle => value.clone_into(&mut entry.title),
            Action::WriteRichText => value.clone_into(&mut entry.rtfd),
            // A formatting change also invalidates the saved document even
            // when the string and word count have stayed the same.
            _ => value.clone_into(&mut entry.body),
        }
        entry.touch();
        self.search_index.invalidate(id);
        // Match BLPendingTitle, BLPendingBody and BLPendingArchive.
        self.pending |= match action {
            Action::WriteTitle => 1,
            Action::WriteRichText => 4,
            _ => 2,
        };
        self.status(Status::Saving, "");
        true
    }

    fn insert_entry(&mut self, source: Option<u64>, imported: Option<ImportedDocument>) -> bool {
        if self.journal.next_id == u64::MAX {
            self.present_error(&io::Error::other(
                "The library has reached its document limit.",
            ));
            return false;
        }
        let mut new_id = None;
        if !self.commit(|journal| {
            new_id = match source {
                Some(id) => journal.duplicate(id),
                None => journal.create(),
            };
            if let (Some(id), Some(document)) = (new_id, imported) {
                let Some(entry) = journal.active_mut(id) else {
                    return false;
                };
                entry.kind = document.kind;
                entry.body = document.body;
                entry.title = document.title;
                entry.rtfd = document.archive;
            }
            new_id.is_some()
        }) {
            return false;
        }
        self.selected = new_id;
        if !self
            .selected_entry()
            .is_some_and(|e| self.section.includes(e))
        {
            self.section = Section::Journal;
        }
        self.search.clear();
        self.date = None;
        unsafe { bl_clear_search(self.ui) };
        self.refresh();
        unsafe { bl_focus_title(self.ui) };
        true
    }

    fn edit(&mut self, id: u64, change: impl FnOnce(&mut Entry)) -> bool {
        self.reorganize(|journal| {
            let Some(entry) = journal.active_mut(id) else {
                return false;
            };
            if entry.organization.archived {
                return false;
            }
            entry.checkpoint(true);
            change(entry);
            entry.touch();
            true
        })
    }

    fn reorganize(&mut self, change: impl FnOnce(&mut Journal) -> bool) -> bool {
        if !self.commit(change) {
            return false;
        }
        if !self
            .selected_entry()
            .is_some_and(|entry| self.section.includes(entry))
        {
            self.selected = self.visible_entries().first().map(|entry| entry.id);
        }
        self.refresh();
        true
    }

    // Structural changes include any pending edits in the same atomic write.
    // Keep the current draft and selection intact if that write fails.
    fn commit(&mut self, change: impl FnOnce(&mut Journal) -> bool) -> bool {
        let mut updated = self.journal.clone();
        if !change(&mut updated) {
            return false;
        }
        if let Err(error) = self.store.save(&updated) {
            self.status(Status::SaveFailed, &error.to_string());
            self.present_error(&error);
            return false;
        }
        self.search_index.retain_unchanged(&self.journal, &updated);
        self.journal = updated;
        self.start_checkpoint = true;
        self.pending = 0;
        true
    }

    fn save_before_navigation(&mut self) -> bool {
        self.start_checkpoint = true;
        if let Err(error) = self.flush() {
            self.present_error(&error);
            return false;
        }
        true
    }

    fn flush(&mut self) -> io::Result<()> {
        if self.pending != 0 {
            if let Err(error) = self.store.save(&self.journal) {
                self.status(Status::SaveFailed, &error.to_string());
                return Err(error);
            }
            self.pending = 0;
            self.render_entries();
            self.status(Status::Saved, "");
        }
        Ok(())
    }

    fn refresh(&self) {
        self.render_entries();
        self.render_editor();
    }

    fn render_entries(&self) {
        let date = self.date.map(|date| date.to_string()).unwrap_or_default();
        let folders = serde_json::json!(self.journal.folder_paths()).to_string();
        unsafe {
            bl_filters(
                self.ui,
                self.section,
                date.as_str().into(),
                "".into(),
                folders.as_str().into(),
                "{}".into(),
            );
        }
        self.emit_list(self.ranked_entries(&self.search).into_iter());
    }

    fn emit_list<'a>(&self, hits: impl Iterator<Item = Hit<'a>>) {
        self.emit_list_with_selection(hits, self.selected);
    }

    fn emit_list_with_selection<'a>(
        &self,
        hits: impl Iterator<Item = Hit<'a>>,
        selected: Option<u64>,
    ) {
        unsafe { bl_list_begin(self.ui) };
        for hit in hits {
            let entry = hit.entry;
            unsafe {
                bl_list_add(
                    self.ui,
                    entry.id,
                    entry.date().to_string().as_str().into(),
                    entry.display_title().into(),
                    hit.snippet().as_str().into(),
                    "".into(),
                    entry.favorite,
                    entry.kind,
                    entry.modified_at,
                    entry.folder.as_str().into(),
                    entry.pin.unwrap_or(0),
                    (entry.rtfd.len() + entry.body.len()) as u64,
                    entry.word_count() as u64,
                    hit.scope.as_str().into(),
                    hit.target.as_str().into(),
                    serde_json::json!({"created":entry.created_at, "organization":entry.organization.listing()}).to_string().as_str().into(),
                );
            }
        }
        unsafe {
            bl_list_end(
                self.ui,
                selected.unwrap_or(0),
                self.journal
                    .entries
                    .iter()
                    .any(|entry| self.section.includes(entry)),
            )
        };
    }

    fn render_editor(&self) {
        unsafe {
            if let Some(entry) = self.selected_entry() {
                bl_editor(
                    self.ui,
                    entry.id,
                    entry.date().to_string().as_str().into(),
                    entry.title.as_str().into(),
                    entry.body.as_str().into(),
                    entry.rtfd.as_str().into(),
                    "".into(),
                    entry.favorite,
                    entry.is_trashed(),
                    entry.kind,
                    entry.organization.archived,
                );
            } else {
                bl_editor(
                    self.ui,
                    0,
                    "".into(),
                    "".into(),
                    "".into(),
                    "".into(),
                    "".into(),
                    false,
                    false,
                    FileKind::Document,
                    false,
                );
            }
        }
        self.status(
            if self.pending == 0 {
                Status::Saved
            } else {
                Status::Saving
            },
            "",
        );
    }

    fn status(&self, status: Status, message: &str) {
        let words = self.selected_entry().map_or(0, Entry::word_count);
        let path = self.store.path().to_string_lossy();
        unsafe {
            bl_status(
                self.ui,
                status,
                words,
                message.into(),
                path.as_ref().into(),
                self.store.verified_at(),
                self.pending,
            )
        };
    }

    fn present_error(&self, error: &io::Error) {
        unsafe { bl_present_error(self.ui, error.to_string().as_str().into()) };
    }
}

// AppKit calls both functions synchronously on its main thread. It passes the
// original App pointer and keeps each text buffer valid until the call returns.
#[no_mangle]
unsafe extern "C" fn breathless_ready(context: *mut c_void, ui: *mut c_void) -> bool {
    let app = &mut *context.cast::<App>();
    app.ui = ui;
    app.handle(Action::Ready, 0, "")
}

#[no_mangle]
unsafe extern "C" fn breathless_action(
    context: *mut c_void,
    action: Action,
    entry: u64,
    text: Text,
) -> bool {
    let value = if text.len == 0 {
        ""
    } else {
        match str::from_utf8(slice::from_raw_parts(text.data, text.len)) {
            Ok(value) => value,
            Err(_) => return false,
        }
    };
    let app = &mut *context.cast::<App>();
    app.handle(action, entry, value)
}

fn main() {
    let open = Store::directory().and_then(|directory| {
        Store::open(directory.clone()).map_err(|error| {
            io::Error::new(
                error.kind(),
                format!("{}\n\n{}", error, directory.display()),
            )
        })
    });
    let (store, journal) = match open {
        Ok(open) => open,
        Err(error) => {
            unsafe { bl_startup_error(error.to_string().as_str().into()) };
            std::process::exit(1);
        }
    };
    let section = Section::Journal;
    let selected = journal.in_section(section).first().map(|entry| entry.id);
    let mut app = App {
        store,
        journal,
        selected,
        section,
        ui: std::ptr::null_mut(),
        search: String::new(),
        search_index: SearchIndex::default(),
        date: None,
        pending: 0,
        start_checkpoint: true,
    };
    unsafe { bl_run(std::ptr::from_mut(&mut app).cast()) };
}
