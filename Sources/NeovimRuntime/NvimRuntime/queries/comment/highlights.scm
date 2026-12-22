(tag
 (name) @ui.text
 (user)? @constant)

; Hint level tags
((tag (name) @comment.todo)
 (#any-of? @comment.todo "HINT" "MARK" "PASSED" "STUB" "MOCK" "TIP"))

("text" @comment.todo
 (#any-of? @comment.todo "HINT" "MARK" "PASSED" "STUB" "MOCK" "TIP"))

; Info level tags
((tag (name) @comment.note)
 (#any-of? @comment.note "INFO" "NOTE" "TODO" "TO-DO" "PERF" "OPTIMIZE" "PERFORMANCE" "QUESTION" "ASK" "REVIEW" "PR" "CR"))

("text" @comment.note
 (#any-of? @comment.note "INFO" "NOTE" "TODO" "TO-DO" "PERF" "OPTIMIZE" "PERFORMANCE" "QUESTION" "ASK" "REVIEW" "PR" "CR"))

; Warning level tags
((tag (name) @comment.warning)
 (#any-of? @comment.warning "HACK" "WARN" "WARNING" "TEST" "TEMP"))

("text" @comment.warning
 (#any-of? @comment.warning "HACK" "WARN" "WARNING" "TEST" "TEMP"))

; Error level tags
((tag (name) @comment.error)
 (#any-of? @comment.error "BUG" "FIXME" "ISSUE" "XXX" "FIX" "SAFETY" "FIXIT" "FAILED" "DEBUG" "INVARIANT" "COMPLIANCE" "PANIC"))

("text" @comment.error
 (#any-of? @comment.error "BUG" "FIXME" "ISSUE" "XXX" "FIX" "SAFETY" "FIXIT" "FAILED" "DEBUG" "INVARIANT" "COMPLIANCE" "PANIC"))

; Issue number (#123)
("text" @number
 (#match? @number "^#[0-9]+$"))

; User mention (@user)
("text" @tag
 (#match? @tag "^[@][a-zA-Z0-9_-]+$"))

(uri) @markup.link.url
