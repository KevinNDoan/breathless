#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *data;
    size_t len;
} BLText;

typedef enum : uint32_t {
    BLReady,
    BLCreate,
    BLSelect,
    BLSave,
    BLFlush,
    BLWriteTitle,
    BLWriteBody,
    BLSearch,
    BLSetSection,
    BLRename,
    BLDuplicate,
    BLToggleFavorite,
    BLSetTags,
    BLSetDate,
    BLFilterTag,
    BLFilterDate,
    BLClearFilters,
    BLMoveToTrash,
    BLRestore,
    BLPurge,
    BLEmptyTrash,
    BLExport,
    BLWriteRichText,
    BLListVersions,
    BLPreviewVersion,
    BLRestoreVersion,
    BLImportDocument,
    BLPreviewSearch,
    BLLibraryQuery,
    BLLibraryEdit,
} BLAction;

typedef enum : uint32_t {
    BLJournalSection,
    BLFavoritesSection,
    BLTrashSection,
    BLDocumentsSection,
    BLLatexSection,
    BLManuscriptsSection,
} BLSection;

typedef enum : uint32_t {
    BLDocument, BLLatex, BLManuscript,
} BLFileKind;

typedef enum : uint32_t {
    BLSaved,
    BLSaving,
    BLSaveFailed,
} BLStatus;

bool breathless_action(void *context, BLAction action, uint64_t entry, BLText text);

void bl_run(void *context);
void bl_startup_error(BLText detail);
void bl_present_error(void *ui, BLText detail);
void bl_library_result(void *ui, BLText result);
void bl_clear_search(void *ui);
void bl_focus_title(void *ui);
void bl_filters(void *ui, BLSection section, BLText date, BLText tag, BLText tags, BLText counts);
void bl_list_begin(void *ui);
void bl_list_add(void *ui, uint64_t entry, BLText date, BLText title, BLText preview, BLText tags, bool favorite, BLFileKind kind, uint64_t modified, BLText folder, uint64_t pin, uint64_t bytes, uint64_t words, BLText scope, BLText target, BLText metadata);
void bl_list_end(void *ui, uint64_t selected, bool has_entries);
void bl_editor(void *ui, uint64_t entry, BLText date, BLText title, BLText body, BLText rtfd, BLText tags,
               bool favorite, bool trashed, BLFileKind kind, bool archived);
enum : uint32_t {
    BLPendingTitle = 1, BLPendingBody = 2, BLPendingArchive = 4
};
void bl_status(void *ui, BLStatus status, size_t words, BLText detail, BLText destination, double verified, uint32_t pending);
bool bl_write_export(void *ui, BLText markdown);

// The native controller supplies its retained lifetime for all render calls.
bool breathless_ready(void *context, void *ui);

void bl_version(void *ui, uint64_t index, uint64_t captured, BLText title, BLText milestone);
void bl_version_content(void *ui, BLText title, BLText date, BLText tags, BLText body, BLText rtfd);

// The native test fixture supplies its own in-memory preview callbacks.
// Snapshot creation is main-thread only. Ranking is serial and may be canceled.
void *breathless_preview_snapshot(const void *,BLText);
uint64_t breathless_cancel_preview(void);
char *breathless_preview_rank(const void *,uint64_t,BLText);
void breathless_preview_free(char *);
void breathless_preview_destroy(void *);
