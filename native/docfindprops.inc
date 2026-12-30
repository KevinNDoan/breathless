// Document search state belongs to this window, never to the saved text.
@property (nonatomic, strong) NSArray<NSValue *> *documentMatches;
@property (nonatomic, copy) NSString *documentNeedle;
@property (nonatomic, strong) NSButton *findDisclosure, *searchOptions, *searchPrevious, *searchNext;
@property BOOL findCaseSensitive, findWholeWords, findIgnoreAccents, replacingMatches;
@property BOOL searchRegex,reviewMatches;
@property (strong) NSValue *fixedSearchRange;
@property (strong) NSRegularExpression *searchPattern;
@property (strong) NSString *patternError,*filterFont;
@property BOOL filterHighlight;
@property (strong) NSMutableDictionary *captures;
- (void)refreshDocumentSearch;
- (BOOL)handleSearchCommand:(SEL)command inField:(NSControl *)control;
