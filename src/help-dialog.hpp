#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void help_dialog_show(const char *local_ip, const char *external_ip,
		      const char *version, const char *locale);

/* Put text on the system clipboard (Qt lives on the C++ side) */
void irl_clipboard_set_text(const char *text);

#ifdef __cplusplus
}
#endif
