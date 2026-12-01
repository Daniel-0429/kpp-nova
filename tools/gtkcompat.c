/* Minimal GTK2 compatibility shim for Kindle 5.12 (GTK 2.20).
 * KPP (5.13.7) calls gtk_entry_set_placeholder_text, added in GTK 2.22.
 * No-op is enough: placeholder is cosmetic. */
void gtk_entry_set_placeholder_text(void *entry, const char *text) {
    (void)entry;
    (void)text;
}
