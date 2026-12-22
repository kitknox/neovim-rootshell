[
  (true)
  (false)
] @boolean
(null) @constant.builtin
(number) @number

(string) @string
(escape_sequence) @string.escape

(pair
  key: (_) @variable.member)

(comment) @comment

["," ":"] @punctuation.delimiter
[
  "["
  "]"
  "{"
  "}"
] @punctuation.bracket
