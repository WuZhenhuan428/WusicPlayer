add_library(wusic_service STATIC
    command/binding_store.cpp
    command/binding_store.h
    command/command_conflicts.cpp
    command/command_conflicts.h
    command/command_service.cpp
    command/command_service.h

    playback_service.cpp
    playback_service.h

    playback_restore_service.cpp
    playback_restore_service.h

    library_interaction_service.cpp
    library_interaction_service.h
    tag_writeback_service.cpp
    tag_writeback_service.h

    display_text_service.cpp
    display_text_service.h
    pending_tag_store.cpp
    pending_tag_store.h

    theme_service.cpp
    theme_service.h

    notification_service/i_notification_display.h
    notification_service/notification_service.cpp
    notification_service/notification_service.h
)

target_link_libraries(wusic_service
    PUBLIC
        Qt6::Core
        Qt6::Widgets
        Qt6::Sql
        magic_enum::magic_enum
        wusic_core
        wusic_headers
)