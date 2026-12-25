idf_component_register(
    SRCS 
        "main.c" 
        "message_server.c" 
        "message_data.c"
        "engine_sim.c"
        "engine_sim_replay.c"
        "ui_menu.c"
        "../managed_components/lvgl__lvgl/frontend/message.c" 
        "../managed_components/lvgl__lvgl/frontend/ui_chrome.c"
        "../managed_components/lvgl__lvgl/frontend/ui_icons.c"
        "../managed_components/lvgl__lvgl/frontend/ui_fonts.c"        
        "../managed_components/lvgl__lvgl/frontend/ui_splash.c"   
        "../managed_components/lvgl__lvgl/frontend/ui_rev.c"
        "../managed_components/lvgl__lvgl/frontend/ui_pictures.c"
    INCLUDE_DIRS 
        "." 
        "../managed_components/lvgl__lvgl/frontend/header/."
    REQUIRES fonts gui_paint image io_extension sd ws_i2c usart ws_gpio rgb_lcd_port esp_wifi esp_event esp_netif esp_http_server nvs_flash
    EMBED_TXTFILES "message_editor.html"
    WHOLE_ARCHIVE
    )

foreach(size 14 16 18 20 24 28)
    if(CONFIG_LV_FONT_MONTSERRAT_${size})
        target_sources(${COMPONENT_LIB} PRIVATE "message_fonts/message_umlaut_${size}.c")
    endif()
endforeach()

idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_options(${lvgl_lib} PRIVATE -Wno-format)

target_add_binary_data(${COMPONENT_LIB} "menu_icons/rev.argb" BINARY ALIGN 4)
target_add_binary_data(${COMPONENT_LIB} "menu_icons/pictures.argb" BINARY ALIGN 4)
target_add_binary_data(${COMPONENT_LIB} "menu_icons/message.argb" BINARY ALIGN 4)