#pragma once
extern int russian;
void language_init(void);
void language_save(void);
const char *tr(const char *text);
unsigned folded(const char **s);
