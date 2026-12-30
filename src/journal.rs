use chrono::{DateTime, Datelike, Local, NaiveDate};
use serde::{Deserialize, Serialize};
use std::{
    cell::Cell,
    cmp::Reverse,
    collections::BTreeSet,
    env,
    fs::{self, DirBuilder, File, OpenOptions},
    io::{self, BufWriter, Read, Write},
    os::{
        fd::AsRawFd,
        unix::fs::{DirBuilderExt, FileExt, OpenOptionsExt},
    },
    path::PathBuf,
    time::{SystemTime, UNIX_EPOCH},
};

const FORMAT_VERSION: u32 = 7;

#[repr(u32)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum FileKind {
    #[default]
    Document,
    Latex,
    Manuscript,
}

// Libraries through v5 distinguished documents and projects with a boolean.
fn read_kind<'de, D: serde::Deserializer<'de>>(d: D) -> Result<FileKind, D::Error> {
    #[derive(Deserialize)]
    #[serde(untagged)]
    enum StoredKind {
        Name(FileKind),
        Legacy(bool),
    }
    Ok(match StoredKind::deserialize(d)? {
        StoredKind::Name(kind) => kind,
        StoredKind::Legacy(true) => FileKind::Latex,
        StoredKind::Legacy(false) => FileKind::Document,
    })
}

#[repr(u32)]
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Section {
    Journal,
    Favorites,
    Trash,
    Documents,
    Latex,
    Manuscripts,
}

impl Section {
    pub fn from_index(index: u64) -> Option<Self> {
        match index {
            0 => Some(Self::Journal),
            1 => Some(Self::Favorites),
            2 => Some(Self::Trash),
            3 => Some(Self::Documents),
            4 => Some(Self::Latex),
            5 => Some(Self::Manuscripts),
            _ => None,
        }
    }

    pub fn includes(self, entry: &Entry) -> bool {
        match self {
            Self::Journal => !entry.is_trashed(),
            Self::Favorites => entry.favorite && !entry.is_trashed(),
            Self::Trash => entry.is_trashed(),
            Self::Documents => !entry.is_trashed() && entry.kind == FileKind::Document,
            Self::Latex => !entry.is_trashed() && entry.kind == FileKind::Latex,
            Self::Manuscripts => !entry.is_trashed() && entry.kind == FileKind::Manuscript,
        }
    }
}

fn timestamp() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs()
}

pub fn parse_date(value: &str) -> Option<NaiveDate> {
    let date = NaiveDate::parse_from_str(value, "%Y-%m-%d").ok()?;
    (1..=9999).contains(&date.year()).then_some(date)
}

#[derive(Clone, Deserialize, Serialize)]
pub struct Revision {
    pub captured: u64,
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub milestone: String,
    pub title: String,
    pub body: String,
    #[serde(default, rename = "archive", alias = "rtfd")]
    pub rtfd: String,
    pub date: NaiveDate,
    pub tags: Vec<String>,
}

// Optional organizer metadata travels with portable copies. None of these
// fields grants access to an external URL or changes the body encoding.
#[derive(Clone, Default, PartialEq, Eq, Deserialize, Serialize)]
#[serde(default)]
pub struct Organization {
    pub aliases: Vec<String>,
    pub inbox: bool,
    pub archived: bool,
    pub description: String,
    pub imported: String,
    pub trash_event: String,
    #[serde(default, skip_serializing_if = "std::collections::BTreeMap::is_empty")]
    pub planning: std::collections::BTreeMap<String, String>,
}
impl Organization {
    pub fn listing(&self) -> serde_json::Value {
        serde_json::json!({"aliases":self.aliases,"archived":self.archived,"inbox":self.inbox,"description":self.description,"trash_event":self.trash_event,"imported":self.imported})
    }
    fn empty(&self) -> bool {
        self == &Self::default()
    }
}

#[derive(Clone, Deserialize, Serialize)]
pub struct Entry {
    #[serde(default, skip_serializing_if = "Organization::empty")]
    pub organization: Organization,
    pub id: u64,
    pub created_at: u64,
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub folder: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub pin: Option<u64>,
    #[serde(default)]
    pub modified_at: u64,
    #[serde(default, alias = "latex", deserialize_with = "read_kind")]
    pub kind: FileKind,
    pub title: String,
    pub body: String,
    // Flattened RTFD or a serialized LaTeX or manuscript project. Search uses the main
    // text separately without decoding embedded images and project files.
    #[serde(default, skip_serializing_if = "String::is_empty")]
    #[serde(rename = "archive", alias = "rtfd")]
    pub rtfd: String,
    #[serde(default)]
    pub(crate) date: Option<NaiveDate>,
    #[serde(default)]
    pub favorite: bool,
    #[serde(default)]
    pub tags: Vec<String>,
    #[serde(default)]
    pub(crate) trashed_at: Option<u64>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub history: Vec<Revision>,
}

impl Entry {
    pub fn matches_library_view(&self, folder: &str, special: &str) -> bool {
        let included = match special {
            "Inbox" => self.organization.inbox,
            "Archived" => self.organization.archived,
            _ => true,
        };
        included
            && (folder.is_empty()
                || std::iter::once(&self.folder)
                    .chain(&self.organization.aliases)
                    .any(|name| {
                        name == folder
                            || name
                                .strip_prefix(folder)
                                .is_some_and(|rest| rest.starts_with('/'))
                    }))
    }
    pub fn new(id: u64) -> Self {
        Self {
            id,
            organization: Organization::default(),
            created_at: timestamp(),
            folder: String::new(),
            pin: None,
            modified_at: timestamp(),
            kind: FileKind::Document,
            title: String::new(),
            body: String::new(),
            rtfd: String::new(),
            date: Some(Local::now().date_naive()),
            favorite: false,
            tags: Vec::new(),
            trashed_at: None,
            history: Vec::new(),
        }
    }

    // Autosaves in a single burst share a checkpoint. Explicit saves,
    // navigating away and restoring a version end that burst.
    pub fn checkpoint(&mut self, force: bool) {
        let now = timestamp();
        if let Some(last) = self.history.last() {
            if (!force && now.saturating_sub(last.captured) < 120)
                || (last.title == self.title
                    && last.body == self.body
                    && last.rtfd == self.rtfd
                    && last.date == self.date()
                    && last.tags == self.tags)
            {
                return;
            }
        } else if self.title.is_empty()
            && self.body.is_empty()
            && self.rtfd.is_empty()
            && self.tags.is_empty()
        {
            return;
        }
        self.history.push(Revision {
            captured: now,
            milestone: String::new(),
            title: self.title.clone(),
            body: self.body.clone(),
            rtfd: self.rtfd.clone(),
            date: self.date(),
            tags: self.tags.clone(),
        });

        // Bound the extra space used by photo-heavy entries while always
        // retaining the immediately preceding state for recovery.
        let mut bytes = 0usize;
        let mut keep = 0;
        let mut cut = false;
        self.history.reverse();
        self.history.retain(|item| {
            if !item.milestone.is_empty() {
                return true;
            }
            bytes += item.rtfd.len() + item.body.len() + item.title.len();
            cut |= keep == 30 || (keep > 0 && bytes > 32 * 1024 * 1024);
            keep += 1;
            !cut
        });
        self.history.reverse();
    }

    pub fn restore_revision(&mut self, index: usize) -> bool {
        if self.is_trashed() || self.organization.archived {
            return false;
        }
        let Some(old) = self.history.get(index).cloned() else {
            return false;
        };
        self.checkpoint(true);
        self.touch();
        self.title = old.title;
        self.body = old.body;
        self.rtfd = old.rtfd;
        self.tags = old.tags;
        self.date = Some(old.date);
        true
    }

    pub fn touch(&mut self) {
        self.modified_at = timestamp();
    }

    pub fn date(&self) -> NaiveDate {
        self.date.unwrap_or_else(|| {
            i64::try_from(self.created_at)
                .ok()
                .and_then(|seconds| DateTime::from_timestamp(seconds, 0))
                .map(|time| time.with_timezone(&Local).date_naive())
                .filter(|day| (1..=9999).contains(&day.year()))
                .unwrap_or_else(|| Local::now().date_naive())
        })
    }

    pub fn set_date(&mut self, date: NaiveDate) {
        self.date = Some(date);
    }

    pub fn is_trashed(&self) -> bool {
        self.trashed_at.is_some()
    }

    pub fn display_title(&self) -> &str {
        let title = self.title.trim();
        if title.is_empty() {
            if self.kind == FileKind::Manuscript {
                "Untitled manuscript"
            } else if self.kind == FileKind::Latex {
                "Untitled project"
            } else {
                "Untitled document"
            }
        } else {
            title
        }
    }

    pub fn word_count(&self) -> usize {
        self.body
            .lines()
            .map(|line| {
                // List prefixes and inline images aren't words in the document.
                let line = line
                    .split_once(' ')
                    .filter(|(prefix, _)| {
                        *prefix == "•"
                            || prefix.strip_suffix('.').is_some_and(|number| {
                                !number.is_empty() && number.bytes().all(|b| b.is_ascii_digit())
                            })
                    })
                    .map_or(line, |(_, content)| content);
                line.split(|ch: char| ch.is_whitespace() || ch == '\u{fffc}')
                    .filter(|word| !word.is_empty())
                    .count()
            })
            .sum()
    }

    pub fn preview(&self) -> String {
        self.body
            .replace('\u{fffc}', " [Image] ")
            .split_whitespace()
            .flat_map(|word| word.chars().chain(std::iter::once(' ')))
            .take(120)
            .collect::<String>()
            .trim_end()
            .to_owned()
    }

    pub fn markdown(&self, heading: &str) -> String {
        let title = self
            .display_title()
            .split_whitespace()
            .collect::<Vec<_>>()
            .join(" ");
        let mut literal = String::new();
        for ch in title.chars() {
            if matches!(
                ch,
                '\\' | '`' | '*' | '_' | '[' | ']' | '<' | '>' | '#' | '&'
            ) {
                literal.push('\\');
            }
            literal.push(ch);
        }
        let mut output = format!("{heading} {literal}\n\n{}\n", self.date());
        output.push('\n');
        output.push_str(&self.body.replace('\u{fffc}', "[Image]"));
        if !output.ends_with('\n') {
            output.push('\n');
        }
        output
    }
}

#[derive(Clone, Deserialize, Serialize)]
pub struct Journal {
    version: u32,
    pub next_id: u64,
    #[serde(default, skip_serializing_if = "BTreeSet::is_empty")]
    pub folders: BTreeSet<String>,
    pub entries: Vec<Entry>,
}

impl Default for Journal {
    fn default() -> Self {
        Self {
            version: FORMAT_VERSION,
            next_id: 1,
            folders: BTreeSet::new(),
            entries: Vec::new(),
        }
    }
}

impl Journal {
    pub(crate) fn supported(&self) -> bool {
        (1..=FORMAT_VERSION).contains(&self.version)
    }
    pub fn entry(&self, id: u64) -> Option<&Entry> {
        self.index(id).map(|index| &self.entries[index])
    }

    pub fn active_mut(&mut self, id: u64) -> Option<&mut Entry> {
        let index = self.index(id)?;
        let entry = &mut self.entries[index];
        (!entry.is_trashed()).then_some(entry)
    }

    fn index(&self, id: u64) -> Option<usize> {
        self.entries
            .binary_search_by_key(&id, |entry| entry.id)
            .ok()
    }

    pub fn create(&mut self) -> Option<u64> {
        let id = self.next_id;
        self.next_id = id.checked_add(1)?;
        self.entries.push(Entry::new(id));
        Some(id)
    }

    pub fn duplicate(&mut self, source: u64) -> Option<u64> {
        let original = self.entry(source)?.clone();
        if original.is_trashed() {
            return None;
        }
        let id = self.create()?;
        let entry = self.entries.last_mut()?;
        entry.title = format!("{} copy", original.display_title());
        entry.date = Some(original.date());
        entry.kind = original.kind;
        entry.folder = original.folder;
        entry.body = original.body;
        entry.rtfd = original.rtfd;
        entry.tags = original.tags;
        Some(id)
    }

    pub fn trash(&mut self, id: u64) -> bool {
        let Some(entry) = self.active_mut(id) else {
            return false;
        };
        entry.organization.trash_event = format!("{}-{id}", timestamp());
        entry.trashed_at = Some(timestamp());
        true
    }

    pub fn restore(&mut self, id: u64) -> bool {
        let Some(index) = self.index(id) else {
            return false;
        };
        self.entries[index].organization.trash_event.clear();
        self.entries[index].trashed_at.take().is_some()
    }

    pub fn purge(&mut self, id: u64) -> bool {
        let Some(index) = self.index(id) else {
            return false;
        };
        if !self.entries[index].is_trashed() {
            return false;
        }
        self.entries.remove(index);
        true
    }

    pub fn empty_trash(&mut self) -> bool {
        let before = self.entries.len();
        self.entries.retain(|entry| !entry.is_trashed());
        before != self.entries.len()
    }

    pub fn in_section(&self, section: Section) -> Vec<&Entry> {
        let mut entries: Vec<_> = self
            .entries
            .iter()
            .filter(|entry| section.includes(entry))
            .collect();
        if section == Section::Trash {
            entries.sort_unstable_by_key(|entry| Reverse((entry.trashed_at, entry.id)));
        } else {
            entries.sort_unstable_by_key(|entry| Reverse((entry.date(), entry.id)));
        }
        entries
    }

    /// Existing libraries stored only paths on documents. Include their
    /// ancestors, even when the only document in a folder is in the Trash.
    pub fn folder_paths(&self) -> BTreeSet<String> {
        let mut paths = BTreeSet::new();
        let documents = self
            .entries
            .iter()
            .flat_map(|e| std::iter::once(&e.folder).chain(&e.organization.aliases));
        for path in self.folders.iter().chain(documents) {
            let mut name = path.as_str();
            while !name.is_empty() && paths.insert(name.to_owned()) {
                name = name.rsplit_once('/').map_or("", |(parent, _)| parent);
            }
        }
        paths
    }

    pub fn markdown(&self) -> String {
        let entries: Vec<_> = self
            .in_section(Section::Journal)
            .iter()
            .map(|entry| entry.markdown("##"))
            .collect();
        format!("# breathless\n\n{}", entries.join("\n---\n\n"))
    }
}

// Read the actual staged bytes back at each offset, without making another
// archive-sized copy or serializing the journal twice. Positional reads leave
// the sequential write cursor alone.
struct CheckedOutput<'a> {
    file: &'a mut File,
    offset: u64,
    scratch: Vec<u8>,
}

impl Write for CheckedOutput<'_> {
    fn write(&mut self, bytes: &[u8]) -> io::Result<usize> {
        self.file.write_all(bytes)?;
        for part in bytes.chunks(self.scratch.len()) {
            let readback = &mut self.scratch[..part.len()];
            self.file.read_exact_at(readback, self.offset)?;
            if readback != part {
                return Err(io::Error::other(
                    "The library did not match its staged data. The previous save is unchanged.",
                ));
            }
            self.offset += part.len() as u64;
        }
        Ok(bytes.len())
    }

    fn flush(&mut self) -> io::Result<()> {
        self.file.flush()
    }
}

pub struct Store {
    path: PathBuf,
    verified: Cell<Option<SystemTime>>,
    // Hold the exclusive lock until this process closes the journal.
    _lock: File,
}

impl Store {
    pub fn directory() -> io::Result<PathBuf> {
        if let Some(path) = env::var_os("BREATHLESS_DATA_DIR") {
            if !path.is_empty() {
                return Ok(PathBuf::from(path));
            }
        }
        let home = env::var_os("HOME")
            .ok_or_else(|| io::Error::new(io::ErrorKind::NotFound, "HOME is unavailable"))?;
        Ok(PathBuf::from(home).join("Library/Application Support/breathless"))
    }

    pub fn open(directory: PathBuf) -> io::Result<(Self, Journal)> {
        DirBuilder::new()
            .recursive(true)
            .mode(0o700)
            .create(&directory)?;
        let lock = OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .truncate(false)
            .mode(0o600)
            .open(directory.join("journal.lock"))?;
        // `flock` holds the lock for the lifetime of this file descriptor.
        if unsafe { libc::flock(lock.as_raw_fd(), libc::LOCK_EX | libc::LOCK_NB) } != 0 {
            let error = io::Error::last_os_error();
            return if error.kind() == io::ErrorKind::WouldBlock {
                Err(io::Error::new(
                    error.kind(),
                    "This library is already open in another breathless window.",
                ))
            } else {
                Err(error)
            };
        }

        let path = std::path::absolute(directory.join("journal.json"))?;
        let (mut journal, verified): (Journal, _) = match File::open(&path) {
            Ok(mut file) => {
                let mut bytes = Vec::new();
                file.read_to_end(&mut bytes)?;
                (
                    serde_json::from_slice(&bytes).map_err(io::Error::other)?,
                    file.metadata()?.modified().ok(),
                )
            }
            Err(error) if error.kind() == io::ErrorKind::NotFound => (Journal::default(), None),
            Err(error) => return Err(error),
        };
        if !journal.supported() {
            return Err(io::Error::other(
                "This library requires a different version of breathless.",
            ));
        }
        // Entries are kept in creation order and IDs are never reused.
        if journal.next_id == 0
            || journal
                .entries
                .windows(2)
                .any(|pair| pair[0].id >= pair[1].id)
            || journal.entries.first().is_some_and(|entry| entry.id == 0)
            || journal
                .entries
                .last()
                .is_some_and(|entry| entry.id >= journal.next_id)
        {
            return Err(io::Error::other(
                "The library contains invalid document IDs.",
            ));
        }
        for entry in &mut journal.entries {
            if entry.modified_at == 0 {
                entry.modified_at = entry.created_at;
            }
        }
        journal.version = FORMAT_VERSION;
        for entry in &mut journal.entries {
            entry.set_date(entry.date());
        }
        crate::library::rescue(&directory, &journal)?;
        Ok((
            Self {
                path,
                verified: Cell::new(verified),
                _lock: lock,
            },
            journal,
        ))
    }

    pub fn path(&self) -> &std::path::Path {
        &self.path
    }

    pub fn verified_at(&self) -> f64 {
        self.verified
            .get()
            .and_then(|time| time.duration_since(UNIX_EPOCH).ok())
            .map_or(0., |elapsed| elapsed.as_secs_f64())
    }

    pub fn save(&self, journal: &Journal) -> io::Result<()> {
        let temporary = self.path.with_extension("tmp");
        // A previous run's staging file is handled by rescue() on open.
        // Never truncate or clean up a staging path we did not create.
        let mut file = OpenOptions::new()
            .read(true)
            .write(true)
            .create_new(true)
            .mode(0o600)
            .open(&temporary)?;
        let result = (|| {
            const CHUNK: usize = 64 * 1024;
            let mut writer = BufWriter::with_capacity(
                CHUNK,
                CheckedOutput {
                    file: &mut file,
                    offset: 0,
                    scratch: vec![0; CHUNK],
                },
            );
            serde_json::to_writer(&mut writer, journal).map_err(io::Error::other)?;
            writer.flush()?;
            let expected = writer.get_ref().offset;
            drop(writer);
            file.sync_all()?;
            let metadata = file.metadata()?;
            if metadata.len() != expected {
                return Err(io::Error::other(
                    "The staged library has the wrong length. The previous save is unchanged.",
                ));
            }
            fs::rename(&temporary, &self.path)?;
            self.verified.set(Some(
                metadata.modified().unwrap_or_else(|_| SystemTime::now()),
            ));
            Ok(())
        })();
        if result.is_err() {
            let _ = fs::remove_file(&temporary);
        }
        result
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};

    static NEXT_TEST: AtomicUsize = AtomicUsize::new(0);

    struct TestDirectory(PathBuf);

    impl TestDirectory {
        fn new() -> Self {
            let stamp = SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .unwrap()
                .as_nanos();
            let sequence = NEXT_TEST.fetch_add(1, Ordering::Relaxed);
            Self(env::temp_dir().join(format!(
                "breathless-test-{}-{stamp}-{sequence}",
                std::process::id()
            )))
        }
    }

    impl Drop for TestDirectory {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    #[test]
    fn interrupted_save_is_preserved_separately_and_only_includes_changes() {
        let directory = TestDirectory::new();
        let (store, mut journal) = Store::open(directory.0.clone()).unwrap();
        journal.create().unwrap();
        let id = journal.create().unwrap();
        store.save(&journal).unwrap();
        drop(store);
        journal.active_mut(id).unwrap().body = "recovered".into();
        fs::write(
            directory.0.join("journal.tmp"),
            serde_json::to_vec(&journal).unwrap(),
        )
        .unwrap();
        let (store, original) = Store::open(directory.0.clone()).unwrap();
        assert!(original.entry(id).unwrap().body.is_empty());
        let file = fs::read_dir(directory.0.join("Recovery"))
            .unwrap()
            .next()
            .unwrap()
            .unwrap();
        let result: serde_json::Value =
            serde_json::from_slice(&fs::read(file.path()).unwrap()).unwrap();
        assert_eq!(result["entries"].as_array().unwrap().len(), 1);
        assert_eq!(result["entries"][0]["body"], "recovered");
        drop(store);
        fs::write(directory.0.join("journal.tmp"), b"{truncated").unwrap();
        Store::open(directory.0.clone()).unwrap();
        assert_eq!(
            fs::read_dir(directory.0.join("Recovery")).unwrap().count(),
            2
        );
    }

    #[test]
    fn entries_round_trip_and_search_across_fields() {
        let directory = TestDirectory::new();
        let (store, mut journal) = Store::open(directory.0.clone()).unwrap();
        journal.entries.push(Entry {
            created_at: 100,
            title: "Café".into(),
            body: "Tea\nwith 🍰".into(),
            ..Entry::new(1)
        });
        journal.next_id = 2;
        store.save(&journal).unwrap();
        drop(store);

        let (_store, reopened) = Store::open(directory.0.clone()).unwrap();
        let entry = &reopened.entries[0];
        assert_eq!(reopened.next_id, 2);
        assert_eq!(entry.body, "Tea\nwith 🍰");
        assert_eq!(entry.preview(), "Tea with 🍰");
        assert_eq!(entry.word_count(), 3);
        let search = crate::search::SearchIndex::default();
        assert!(!search.rank(vec![entry], "café tea").is_empty());
        assert!(search.rank(vec![entry], "café coffee").is_empty());
    }

    #[test]
    fn save_receipts_only_advance_when_verified_bytes_are_published() {
        let directory = TestDirectory::new();
        let (store, mut journal) = Store::open(directory.0.clone()).unwrap();
        assert_eq!(store.verified_at(), 0.);
        let id = journal.create().unwrap();
        journal.active_mut(id).unwrap().rtfd = "archive".repeat(40_000);
        store.save(&journal).unwrap();
        let stamp = store.verified_at();
        assert!(stamp > 0. && store.path().is_absolute());
        assert_eq!(
            fs::read(store.path()).unwrap(),
            serde_json::to_vec(&journal).unwrap()
        );
        drop(store);
        let (store, mut journal) = Store::open(directory.0.clone()).unwrap();
        assert_eq!(store.verified_at(), stamp);
        journal.active_mut(id).unwrap().title = "Pending".into();
        let staging = directory.0.join("journal.tmp");
        fs::write(&staging, b"outside change").unwrap();
        assert!(store.save(&journal).is_err());
        assert_eq!(store.verified_at(), stamp);
        assert_eq!(fs::read(&staging).unwrap(), b"outside change");
        fs::remove_file(staging).unwrap();
        store.save(&journal).unwrap();
        assert!(store.verified_at() >= stamp);
    }

    #[test]
    fn a_failed_save_preserves_the_last_good_file() {
        let directory = TestDirectory::new();
        let (store, mut journal) = Store::open(directory.0.clone()).unwrap();
        store.save(&journal).unwrap();
        let before = fs::read(directory.0.join("journal.json")).unwrap();
        fs::create_dir(directory.0.join("journal.tmp")).unwrap();
        journal.entries.push(Entry::new(1));
        journal.next_id = 2;
        assert!(store.save(&journal).is_err());
        assert_eq!(fs::read(directory.0.join("journal.json")).unwrap(), before);
    }

    #[test]
    fn a_second_writer_cannot_open_the_journal() {
        let directory = TestDirectory::new();
        let (store, _) = Store::open(directory.0.clone()).unwrap();
        assert!(
            matches!(Store::open(directory.0.clone()), Err(error) if error.kind() == io::ErrorKind::WouldBlock)
        );
        drop(store);
        assert!(Store::open(directory.0.clone()).is_ok());
    }

    #[test]
    fn unreadable_journal_is_left_alone() {
        let directory = TestDirectory::new();
        fs::create_dir(&directory.0).unwrap();
        let path = directory.0.join("journal.json");
        fs::write(&path, b"incomplete data").unwrap();
        assert!(Store::open(directory.0.clone()).is_err());
        assert_eq!(fs::read(path).unwrap(), b"incomplete data");
    }

    #[test]
    fn existing_journal_migrates_on_its_next_save() {
        let directory = TestDirectory::new();
        fs::create_dir(&directory.0).unwrap();
        let path = directory.0.join("journal.json");
        let original = br#"{"version":1,"next_id":2,"entries":[{"id":1,"created_at":1728000000,"title":"Original","body":"Keep this"}]}"#;
        fs::write(&path, original).unwrap();
        let (store, journal) = Store::open(directory.0.clone()).unwrap();
        let entry = journal.entry(1).unwrap();
        assert_eq!(entry.title, "Original");
        assert_eq!(entry.body, "Keep this");
        assert!(entry.date.is_some());
        assert!(!entry.is_trashed());
        assert_eq!(fs::read(&path).unwrap(), original);
        store.save(&journal).unwrap();
        let disk: serde_json::Value = serde_json::from_slice(&fs::read(&path).unwrap()).unwrap();
        assert_eq!(disk["version"], FORMAT_VERSION);
        assert_eq!(disk["entries"][0]["date"], entry.date().to_string());
    }

    #[test]
    fn version_four_rich_documents_keep_their_archives_and_history() {
        let directory = TestDirectory::new();
        fs::create_dir(&directory.0).unwrap();
        let path = directory.0.join("journal.json");
        let original = br#"{"version":4,"next_id":2,"entries":[{
            "id":1,"created_at":123,"title":"Draft","body":"Latest","rtfd":"current",
            "history":[{"captured":100,"title":"Old","body":"First","rtfd":"older",
                        "date":"2026-01-01","tags":[]}]
        }]}"#;
        fs::write(&path, original).unwrap();
        let (store, journal) = Store::open(directory.0.clone()).unwrap();
        assert_eq!(fs::read(&path).unwrap(), original);
        store.save(&journal).unwrap();
        drop(store);
        let (_, mut upgraded) = Store::open(directory.0.clone()).unwrap();
        let document = upgraded.active_mut(1).unwrap();
        assert!(document.kind == FileKind::Document);
        assert_eq!(document.modified_at, 123);
        assert_eq!(document.rtfd, "current");
        assert!(document.restore_revision(0));
        assert_eq!(document.rtfd, "older");
        assert_eq!(document.history.last().unwrap().rtfd, "current");
    }

    #[test]
    fn trashed_favorites_restore_across_relaunch_and_only_trash_can_be_purged() {
        let directory = TestDirectory::new();
        let (store, mut journal) = Store::open(directory.0.clone()).unwrap();
        let id = journal.create().unwrap();
        journal.active_mut(id).unwrap().favorite = true;
        assert!(!journal.purge(id));
        assert!(journal.trash(id));
        assert!(journal.active_mut(id).is_none());
        assert!(journal.in_section(Section::Favorites).is_empty());
        store.save(&journal).unwrap();
        drop(store);

        let (_store, mut reopened) = Store::open(directory.0.clone()).unwrap();
        assert_eq!(reopened.in_section(Section::Trash)[0].id, id);
        assert!(reopened.restore(id));
        assert_eq!(reopened.in_section(Section::Favorites)[0].id, id);
        let active = reopened.create().unwrap();
        assert!(reopened.trash(id));
        assert!(reopened.empty_trash());
        assert!(reopened.entry(id).is_none());
        assert!(reopened.entry(active).is_some());
    }

    #[test]
    fn checkpoints_coalesce_and_restore_without_losing_the_newer_document() {
        let directory = TestDirectory::new();
        let (store, mut journal) = Store::open(directory.0.clone()).unwrap();
        let id = journal.create().unwrap();
        let entry = journal.active_mut(id).unwrap();
        entry.checkpoint(true);
        assert!(entry.history.is_empty());
        entry.title = "First".into();
        entry.body = "Original".into();
        entry.rtfd = "photo".into();
        entry.tags.push("Garden".into());
        entry.checkpoint(true);
        entry.body = "Later".into();
        entry.checkpoint(false);
        assert_eq!(entry.history.len(), 1);
        entry.checkpoint(true);
        entry.checkpoint(true);
        assert_eq!(entry.history.len(), 2);
        entry.title = "Latest".into();
        entry.rtfd = "second photo".into();
        entry.tags.clear();
        entry.favorite = true;
        assert!(entry.restore_revision(0));
        assert_eq!(entry.body, "Original");
        assert_eq!(entry.rtfd, "photo");
        assert_eq!(entry.tags, ["Garden"]);
        assert!(entry.favorite);
        assert!(!entry.restore_revision(222));
        store.save(&journal).unwrap();
        drop(store);
        let (_, mut reopened) = Store::open(directory.0.clone()).unwrap();
        let entry = reopened.active_mut(id).unwrap();
        assert!(entry.restore_revision(2));
        assert_eq!(entry.title, "Latest");
        assert_eq!(entry.rtfd, "second photo");
        let copy = reopened.duplicate(id).unwrap();
        assert!(reopened.entry(copy).unwrap().history.is_empty());
        assert!(reopened.trash(id));
        assert!(reopened.purge(id));
        assert!(reopened.entry(id).is_none());
    }

    #[test]
    fn manuscript_kind_is_distinct_and_migrates_old_project_flags() {
        for (latex, kind) in [(false, FileKind::Document), (true, FileKind::Latex)] {
            let row = serde_json::json!({"id":1,"created_at":1,"title":"","body":"","latex":latex});
            let old: Entry = serde_json::from_value(row).unwrap();
            assert_eq!(old.kind, kind);
        }
        let mut journal = Journal::default();
        let id = journal.create().unwrap();
        let entry = journal.active_mut(id).unwrap();
        entry.kind = FileKind::Manuscript;
        entry.rtfd = "binder".into();
        entry.checkpoint(true);
        entry.rtfd = "updated".into();
        assert!(entry.restore_revision(0));
        assert_eq!(entry.rtfd, "binder");
        let copy = journal.duplicate(id).unwrap();
        let bytes = serde_json::to_vec(&journal).unwrap();
        let reopened: Journal = serde_json::from_slice(&bytes).unwrap();
        assert_eq!(reopened.entry(copy).unwrap().kind, FileKind::Manuscript);
        assert_eq!(reopened.in_section(Section::Manuscripts).len(), 2);
        assert!(reopened.in_section(Section::Documents).is_empty());
        assert!(reopened.in_section(Section::Latex).is_empty());
    }

    #[test]
    fn latex_projects_survive_revisions_relaunch_and_duplication() {
        let directory = TestDirectory::new();
        let (store, mut journal) = Store::open(directory.0.clone()).unwrap();
        let id = journal.create().unwrap();
        let entry = journal.active_mut(id).unwrap();
        entry.kind = FileKind::Latex;
        entry.body = "Main source".into();
        entry.rtfd = r#"{"files":{"main.tex":"Main source","refs.bib":"Reference"}}"#.into();
        entry.checkpoint(true);
        entry.body = "Changed".into();
        entry.rtfd = "changed project".into();
        store.save(&journal).unwrap();
        drop(store);
        let (_, mut reopened) = Store::open(directory.0.clone()).unwrap();
        let entry = reopened.active_mut(id).unwrap();
        assert!(entry.kind == FileKind::Latex && entry.restore_revision(0));
        assert!(entry.rtfd.contains("refs.bib"));
        assert_eq!(entry.body, "Main source");
        let copy = reopened.duplicate(id).unwrap();
        assert!(reopened.entry(copy).unwrap().kind == FileKind::Latex);
        assert_eq!(reopened.in_section(Section::Latex).len(), 2);
        assert!(reopened.in_section(Section::Documents).is_empty());
    }

    #[test]
    fn checkpoint_retention_keeps_the_latest_thirty_states() {
        let mut entry = Entry::new(1);
        for i in 1..=40 {
            entry.body = format!("draft {i}");
            entry.checkpoint(true);
        }
        assert_eq!(entry.history.len(), 30);
        assert_eq!(entry.history[0].body, "draft 11");
        assert_eq!(entry.history[29].body, "draft 40");
    }

    #[test]
    fn word_count_ignores_images_and_list_markers() {
        let mut entry = Entry::new(1);
        entry.body = "• Write\n12. Take a walk\n\u{fffc}\nOne\u{fffc}two".into();
        assert_eq!(entry.word_count(), 6);
    }

    #[test]
    fn rich_entries_keep_images_through_duplication_and_restore() {
        let directory = TestDirectory::new();
        let (store, mut journal) = Store::open(directory.0.clone()).unwrap();
        let id = journal.create().unwrap();
        let entry = journal.active_mut(id).unwrap();
        entry.body = "Morning\u{fffc}walk".to_owned();
        entry.rtfd = "YXJjaGl2ZQ==".to_owned();
        let copy = journal.duplicate(id).unwrap();
        assert!(journal.trash(copy));
        store.save(&journal).unwrap();
        drop(store);

        let (_, mut journal) = Store::open(directory.0.clone()).unwrap();
        assert!(journal.restore(copy));
        let restored = journal.entry(copy).unwrap();
        assert_eq!(restored.rtfd, "YXJjaGl2ZQ==");
        assert_eq!(restored.word_count(), 2);
        assert_eq!(restored.preview(), "Morning [Image] walk");
        assert!(restored.markdown("#").contains("[Image]"));
    }

    #[test]
    fn dated_entries_preserve_metadata_when_copied_and_export_without_trash() {
        let mut journal = Journal::default();
        let later = parse_date("2025-01-01").unwrap();
        let earlier = parse_date("2024-02-29").unwrap();
        let first = journal.create().unwrap();
        let original = journal.active_mut(first).unwrap();
        original.title = "A *title*".into();
        original.body = "A thought".into();
        original.favorite = true;
        original.tags = vec!["Travel".into(), "quiet time".into()];
        original.set_date(later);

        let second = journal.create().unwrap();
        journal.active_mut(second).unwrap().set_date(earlier);
        let copy = journal.duplicate(first).unwrap();
        let duplicate = journal.entry(copy).unwrap();
        assert_eq!(duplicate.title, "A *title* copy");
        assert_eq!(duplicate.tags, ["Travel", "quiet time"]);
        assert!(crate::search::SearchIndex::default()
            .rank(vec![duplicate], "#travel thought")
            .is_empty());
        assert_eq!(duplicate.date(), later);
        assert!(!duplicate.favorite);
        let ids: Vec<_> = journal
            .in_section(Section::Journal)
            .iter()
            .map(|entry| entry.id)
            .collect();
        assert_eq!(ids, [copy, first, second]);

        journal.trash(first);
        let export = journal.markdown();
        assert!(export.contains("## A \\*title\\* copy\n\n2025-01-01\n\nA thought"));
        assert!(!export.contains("## A \\*title\\*\n"));
    }
}
