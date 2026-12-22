#include "rootshell.h"
#include <string.h>

// HelixKit supplies the remaining grammars through the app. No dlopen,
// duplicated language tables, or cross-runtime parser objects.
extern const TSLanguage *tree_sitter_vim(void);
extern const TSLanguage *tree_sitter_vimdoc(void);
extern const TSLanguage *tree_sitter_query(void);
extern _Thread_local const RSHost *rs_host;

const TSLanguage *rs_parser(const char *name)
{
  if (!strcmp(name, "vim")) return tree_sitter_vim();
  if (!strcmp(name, "vimdoc")) return tree_sitter_vimdoc();
  if (!strcmp(name, "query")) return tree_sitter_query();
  return rs_host->parser(name);
}
