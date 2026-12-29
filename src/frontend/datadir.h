/* N-GAGE-QD-emu: per-executable data directory selection. */
#ifndef NG_DATADIR_H
#define NG_DATADIR_H

/* Returns the data directory with a trailing separator, or NULL on error.
 * The string is owned by this module.  The directory is created if needed.
 * Precedence: ng_data_dir_set() / --data-dir, NGAGE_DATA_DIR environment
 * variable, then "data/" next to the executable. */
const char *ng_data_dir(void);

/* Set an explicit data directory (created if needed, made absolute). */
int ng_data_dir_set(const char *path);

/* Remove --data-dir DIR / --data-dir=DIR from argv and, if present, set it.
 * Returns 0 after printing an error when a value is missing or invalid. */
int ng_data_dir_parse_args(int *argc, char **argv);

#endif
