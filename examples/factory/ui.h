#ifndef UI_H
#define UI_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C"
{
#endif
#define COLOR_BG lv_color_hex(0x0D1117)     // Dark background (GitHub dark)
#define COLOR_CARD lv_color_hex(0x161B22)   // Card background
#define COLOR_DIM lv_color_hex(0x30363D)    // Border / divider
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
        PAGE_START = 0,
        PAGE_HOME,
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
        EVENT_RELAY_SWITCH,
        EVENT_SET_WIFI,
        EVENT_GET_TIME,
    } EventType;

    enum
    {
        ERROR_LCD = 1 << 0, 
        ERROR_TOUCH = 1 << 1, 
        ERROR_LORA = 1 << 2,
        ERROR_GPS = 1 << 3,
        ERROR_ETH = 1 << 4,
        ERROR_ESP32C6 = 1 << 5,
    };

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

    typedef struct
    {
        double latitude;  // 纬度
        double longitude; // 经度
        uint8_t hour;     // 时
        uint8_t minute;   // 分
        uint8_t second;   // 秒
        double speed;     // 速度
        double course;    // 航向
        double altitude;  // 海拔
        uint8_t sats;     // 卫星数
        double hdop;      // 水平精度因子
        uint16_t vdop;    // 垂直精度因子
        uint8_t day;      // 日
        uint8_t month;    // 月
        uint16_t year;    // 年
    } gps_data_t;

    typedef struct
    {
        lv_obj_t *home_time_label;
        lv_obj_t *home_date_label;
        lv_obj_t *app_page_ball_moved;
        lv_obj_t *home_wifi_icon;
        lv_obj_t *home_ble_icon;
        lv_obj_t *home_gps_icon;
    } home_ui_t;

    typedef struct
    {
        lv_obj_t *lora_meg_label;
    } lora_ui_t;

    // 定义用于存储界面标签指针的结构体，方便后续更新
    typedef struct
    {
        lv_obj_t *label_date;
        lv_obj_t *label_time;
        lv_obj_t *label_lat;
        lv_obj_t *label_lon;
        lv_obj_t *label_speed;
        lv_obj_t *label_course;
        lv_obj_t *label_alt;
        lv_obj_t *label_sats;
        lv_obj_t *label_dop;
    } gps_ui_t;

    typedef struct
    {
        lv_obj_t *label_ip;
        lv_obj_t *label_mask;
        lv_obj_t *label_gateway;
        lv_obj_t *label_dns;
        lv_obj_t *label_status;
        lv_obj_t *label_weather;
    } eth_ui_t;

    // 定义 RS485/RS232 页面 UI 控件结构体
    typedef struct
    {
        lv_obj_t *label_title;  // 页面标题
        lv_obj_t *btn_mode;     // 模式切换按钮 (RS485/RS232)
        lv_obj_t *label_mode;   // 当前模式显示标签
        lv_obj_t *ta_send;      // 发送数据文本框
        lv_obj_t *ta_recv;      // 接收数据显示区域
        lv_obj_t *btn_send;     // 发送按钮
        lv_obj_t *btn_clear;    // 清除接收区按钮
        lv_obj_t *label_status; // 状态标签
    } rs_ui_t;

    typedef struct
    {
        lv_obj_t *label_title;            // 页面标题
        lv_obj_t *gpio_mode_button_label; // 页面标题
        lv_obj_t *btn_gpio[8];            // 8 个 GPIO 控制按钮
        lv_obj_t *btn_gpio_label[8];      // 8 个 GPIO 控制按钮
        lv_obj_t *label_gpio[8];          // 8 个 GPIO 状态标签
        lv_obj_t *label_adc1;
        lv_obj_t *label_adc2;
        lv_obj_t *label_adc3;
        lv_obj_t *label_adc4;
        lv_obj_t *label_fin_volt;
    } gpio_ui_t;

    typedef struct
    {
        lv_obj_t *label_wifi_status; // WiFi 状态
        lv_obj_t *btn_wifi;          // WiFi 设置按钮
        lv_obj_t *wifi_ip;           // WiFi 设置按钮
    } set_ui_t;

    static home_ui_t home_ui;
    static lora_ui_t lora_ui;
    static gps_ui_t gps_ui;   // 全局实例
    static eth_ui_t eth_ui;   // 全局实例
    static rs_ui_t rs_ui;     // 全局实例
    static gpio_ui_t gpio_ui; // 全局实例
    static set_ui_t set_ui;   // 全局实例

    void enter_ui(void);
    void button_event_cb(lv_event_t *event);
    void switch_to_page(Page *page);
    static void page_on_destroy(Page *page);
    static void page_on_enter(Page *page);
    static void page_on_leave(Page *page);
    static void scroll_event_cb(lv_event_t *e);
    static void app_icon_event_cb(lv_event_t *e);
    static void dropdown_event_cb(lv_event_t *e);

    static void start_page_on_create(Page *page);
    static void home_page_on_create(Page *page);
    static void lora_page_on_create(Page *page);
    static void gps_page_on_create(Page *page);
    static void eth_page_on_create(Page *page);
    static void rs485_232_page_on_create(Page *page);
    static void gpio_page_on_create(Page *page);
    static void set_page_on_create(Page *page);

    static void timer_manager_callback(lv_timer_t *timer);
    static void home_timer_callback(lv_timer_t *timer);
    static void start_timer_callback(lv_timer_t *timer);
    static void lora_timer_callback(lv_timer_t *timer);
    static void gps_timer_callback(lv_timer_t *timer);
    static void eth_timer_callback(lv_timer_t *timer);
    static void rs485_232_timer_callback(lv_timer_t *timer);
    static void gpio_timer_callback(lv_timer_t *timer);
    static void set_timer_callback(lv_timer_t *timer);

    void trans_setFlag(void);
    void receiver_setFlag(void);

    LV_IMG_DECLARE(_rf_RGB565A8_100x100);
    LV_IMG_DECLARE(_gps_RGB565A8_100x100);
    LV_IMG_DECLARE(_eth_RGB565A8_100x100);
    LV_IMG_DECLARE(_mcu_RGB565A8_100x100);
    LV_IMG_DECLARE(_rs485_RGB565A8_100x100);
    LV_IMG_DECLARE(_set_RGB565A8_100x100);

#ifdef __cplusplus
}
#endif

#endif