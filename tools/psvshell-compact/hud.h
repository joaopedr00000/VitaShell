#ifndef _GUI_H_
#define _GUI_H_
typedef enum { PSVS_GUI_MODE_HIDDEN, PSVS_GUI_MODE_OSD } psvs_gui_mode_t;
psvs_gui_mode_t psvs_gui_get_mode(void);
unsigned psvs_gui_generation(void);
void psvs_gui_input_check(uint32_t buttons);
void psvs_gui_compact(const SceDisplayFrameBuf *fb);
void psvs_gui_restore(const SceDisplayFrameBuf *fb);
int psvs_gui_init(void);
void psvs_gui_deinit(void);
#endif
