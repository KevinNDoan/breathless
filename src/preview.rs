//! An interactive search session owns an immutable copy of the searchable
//! fields. Only the serial preview queue ever touches its independent index.
use crate::{
    journal::{Entry, FileKind},
    App, SearchIndex, Text,
};
use serde_json::json;
use std::{
    ffi::{c_char, c_void, CString},
    sync::atomic::{AtomicU64, Ordering},
};

struct Snapshot {
    entries: Vec<Entry>,
    index: SearchIndex,
}
static GENERATION: AtomicU64 = AtomicU64::new(0);

#[no_mangle]
extern "C" fn breathless_cancel_preview() -> u64 {
    GENERATION.fetch_add(1, Ordering::AcqRel).wrapping_add(1)
}
fn snapshot_entry(e: &Entry) -> Entry {
    let mut item = Entry::new(e.id);
    item.set_date(e.date());
    item.modified_at = e.modified_at;
    item.kind = e.kind;
    item.title = e.display_title().to_owned();
    item.body.clone_from(&e.body);
    item.folder.clone_from(&e.folder);
    item.organization
        .aliases
        .clone_from(&e.organization.aliases);
    if e.kind != FileKind::Document {
        item.rtfd.clone_from(&e.rtfd);
    }
    item
}

#[no_mangle]
unsafe extern "C" fn breathless_preview_snapshot(
    context: *const c_void,
    view: Text,
) -> *mut c_void {
    let app = &*context.cast::<App>();
    if view.len == 0 || view.data.is_null() {
        return std::ptr::null_mut();
    }
    let Ok(filters) = serde_json::from_slice::<serde_json::Value>(std::slice::from_raw_parts(
        view.data, view.len,
    )) else {
        return std::ptr::null_mut();
    };
    let folder = filters["folder"].as_str().unwrap_or("");
    let special = filters["special"].as_str().unwrap_or("");
    let entries = app
        .search_candidates()
        .into_iter()
        .filter(|e| e.matches_library_view(folder, special))
        .map(snapshot_entry)
        .collect();
    Box::into_raw(Box::new(Snapshot {
        entries,
        index: SearchIndex::default(),
    }))
    .cast()
}
#[no_mangle]
unsafe extern "C" fn breathless_preview_destroy(context: *mut c_void) {
    drop(Box::from_raw(context.cast::<Snapshot>()));
}
#[no_mangle]
unsafe extern "C" fn breathless_preview_rank(
    context: *const c_void,
    version: u64,
    text: Text,
) -> *mut c_char {
    let cancelled = || GENERATION.load(Ordering::Acquire) != version;
    if cancelled() || text.len == 0 {
        return std::ptr::null_mut();
    }
    let query = std::str::from_utf8(std::slice::from_raw_parts(text.data, text.len)).unwrap_or("");
    let snapshot = &*context.cast::<Snapshot>();
    let entries = snapshot.entries.iter().collect();
    let results = snapshot.index.rank_until(entries, query, &cancelled);
    if cancelled() {
        return std::ptr::null_mut();
    }
    let rows=results.iter().take(5).map(|hit|json!({"id":hit.entry.id,"title":hit.entry.title,"preview":hit.snippet(),"kind":hit.entry.kind})).collect::<Vec<_>>();
    CString::new(json!(rows).to_string()).unwrap().into_raw()
}
#[no_mangle]
unsafe extern "C" fn breathless_preview_free(text: *mut c_char) {
    drop(CString::from_raw(text));
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn recent_preview_supersedes_work_without_owned_rich_content() {
        let mut original = Entry::new(2);
        original.body = "test tide".to_owned();
        original.rtfd = "not searchable".to_owned();
        let p = snapshot_entry(&original);
        assert!(p.rtfd.is_empty());
        let ptr = Box::into_raw(Box::new(Snapshot {
            entries: vec![p],
            index: SearchIndex::default(),
        }))
        .cast();
        let old = breathless_cancel_preview();
        let new = breathless_cancel_preview();
        unsafe {
            assert!(breathless_preview_rank(ptr, old, "test".into()).is_null());
            let result = breathless_preview_rank(ptr, new, "tide".into());
            assert!(!result.is_null());
            let response: serde_json::Value =
                serde_json::from_slice(std::ffi::CStr::from_ptr(result).to_bytes()).unwrap();
            assert_eq!(response[0]["id"], 2);
            breathless_preview_free(result);
            breathless_preview_destroy(ptr);
        }
    }
}
