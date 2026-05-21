#ifndef UI_H
#define UI_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif
#define SKY_BLUE lv_color_hex(0x2195f6)
#define INDIGO_BLUE lv_color_hex(0x00d4ff)
#define BIG_GREY lv_color_hex(0x2d2d2d)
#define LITTER_GREY lv_color_hex(0xaaaaaa)
#define GREEN lv_color_hex(0x0fc300)
#define DARK_GREY lv_color_hex(0x1E1E1E)
#define WIHTE lv_color_hex(0xffffff)
#define BLACK lv_color_hex(0x000000)

#define CLEAR_BUFFER(buf) memset(buf, 0, MAX_LEN)

    typedef enum
    {
        PAGE_HOME = 0,
        PAGE_LORA,
        PAGE_GPS,
        PAGE_ETH,
        PAGE_RS485_232,
        PAGE_GPIO,
        PAGE_SET,
        PAGE_SIZE,
    } PageType;

    typedef enum
    {
        APP_LORA = 0,
        APP_GPS,
        APP_ETH,
        APP_RS485_232,
        APP_GPIO,
        APP_SET,
        APP_SIZE,
    } AppType;

    typedef enum
    {
        EVENT_NONE = 0,
        EVENT_LORA_TX,
        EVENT_LORA_RX,
        EVENT_LORA_FREQ,
        EVENT_LORA_BW,
        EVENT_LORA_SF,
        EVENT_LORA_CR,
        EVENT_LORA_POWER,
        EVENT_RS485_232_MODE,
        EVENT_RS485_232_TX,
        EVENT_RS485_232_CLEAN,
        EVENT_GPIO_OUT_0,
        EVENT_GPIO_OUT_1,
        EVENT_GPIO_OUT_2,
        EVENT_GPIO_OUT_3,
        EVENT_GPIO_OUT_4,
        EVENT_GPIO_OUT_5,
        EVENT_GPIO_OUT_6,
        EVENT_GPIO_OUT_7,
        EVENT_SET_WIFI,
        EVENT_GET_TIME,
    } EventType;

    typedef struct Page
    {
        lv_obj_t *root;                        // 页面根容器
        lv_group_t *group;                     // scroll_group指针
        lv_timer_t *timer;                     // 页面定时器
        const char *name;                      // 页面名称
        void (*group_cb)(lv_group_t *group);   // 初始化回调
        void (*page_timer)(lv_timer_t *timer); // 初始化回调
        void (*on_create)(struct Page *);      // 初始化回调
        void (*on_destroy)(struct Page *);     // 销毁回调
        void (*on_enter)(struct Page *);       // 页面进入事件
        void (*on_leave)(struct Page *);       // 页面离开事件
        bool is_created;
        PageType id;             // 页面ID
        uint16_t timer_interval; // 页面定时器间隔
        uint32_t timer_counter;  // 计数器
    } Page;

    typedef struct App_Info
    {
        const lv_image_dsc_t *icon_dsc;
        const char *name;
        uint8_t id;
    } app_info_t;

    void button_event_cb(lv_event_t *event);
    static void dropdown_event_cb(lv_event_t *e);
    static void lora_page_on_create(void);

#ifdef __cplusplus
}
#endif

#endif