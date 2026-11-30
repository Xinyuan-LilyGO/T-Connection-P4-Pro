#include "common.h"

extern "C" void factory_start_page_create(Page *page)
{
    ui_style_page(page);

    lv_obj_t *logo = ui_label(page->root, "LILYGO", &lv_font_montserrat_48, UI_ACCENT);
    lv_obj_set_style_text_letter_space(logo, 6, 0);
    lv_obj_align(logo, LV_ALIGN_CENTER, 3, -10);

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, logo);
    lv_anim_set_exec_cb(&anim, ui_set_opacity);
    lv_anim_set_values(&anim, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_duration(&anim, 650);
    lv_anim_set_playback_delay(&anim, 1150);
    lv_anim_set_playback_duration(&anim, 300);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
    lv_anim_start(&anim);

    lv_obj_t *caption = ui_label(page->root, "T-CONNECTION P4 PRO",
                                 &lv_font_montserrat_12, UI_MUTED);
    lv_obj_set_style_text_letter_space(caption, 2, 0);
    lv_obj_align(caption, LV_ALIGN_CENTER, 0, 37);
    lv_obj_set_style_opa(caption, LV_OPA_TRANSP, 0);
    ui_animate_opacity(caption, LV_OPA_TRANSP, LV_OPA_COVER, 450, 350);
}

extern "C" void factory_start_page_timer(Page *page)
{
    // Queue the transition outside the timer callback; retry if the queue is full.
    if (ui_page_switch_async(PAGE_HOME) == RT_EOK)
        page->timer_interval_ms = 0;
}
