#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Register the monitor as a real OBS dock (View -> Docks, persisted layout).
 * Call once from obs_module_post_load. */
void stats_dock_register(const char *locale);
void stats_dock_unregister(void);

/* Toggle the dock's visibility (Tools menu entry) */
void stats_dialog_show(const char *locale);

#ifdef __cplusplus
}
#endif
