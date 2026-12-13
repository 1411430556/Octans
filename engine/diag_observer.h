#ifndef OCTANS_DIAG_OBSERVER_H
#define OCTANS_DIAG_OBSERVER_H

#ifdef __cplusplus
extern "C" {
#endif

/* Called synchronously by the polling worker. The group is a private routing
 * key, never report text. A sink must not wait for the poll mutex or unregister
 * itself. Passing NULL waits for any in-flight callback before returning. */
typedef void (*octans_observer_fn)(void *ctx, const char *group, const char *line);
void octans_observe(octans_observer_fn emit, void *ctx);

#ifdef __cplusplus
}
#endif
#endif
