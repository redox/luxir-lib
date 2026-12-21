/* Feasibility gate for the C archive (Task 2 of the C ABI plan): one function that
   builds and searches a small index with the whole engine, exported from a prelinked
   archive and called from C. Removed once libluxir_c.a has its own consumer tests. */
#ifndef LUXIR_GATE_H
#define LUXIR_GATE_H
#ifdef __cplusplus
extern "C" {
#endif

/* Writes "docs=<n> text_hits=<n> knn_hits=<n>" (or the error) into message; 0 on success. */
int luxir_gate_run(char* message, unsigned long length);

#ifdef __cplusplus
}
#endif
#endif
