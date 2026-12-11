//{{NO_DEPENDENCIES}}
// Microsoft Visual C++ generated include file.
// Used by Resources.rc

// Explorer and Task Manager show the lowest numbered icon group, so this stays at 1.
#define IDI_APPICON                     1

// Shown by Explorer in the Type column and by the Open With dialog. They are referenced from the
// registry as indirect strings (@path,-id), which is what makes them localizable.
#define IDS_SEQUENCE_FILE_TYPE          101
#define IDS_FRIENDLY_APP_NAME           102
#define IDS_APP_DESCRIPTION             103

// The themes the app carries (Themes\*.json), as RCDATA so they can't go missing next to the exe.
// MainWindowStyle.cpp lists them in the order Appearance shows them.
#define IDR_THEME_NIGHT_DRIVE           201
#define IDR_THEME_TACTILE               202
#define IDR_THEME_ALUMINUM              203
#define IDR_THEME_VELLUM                204

// The third-party notices Help > About shows (Notices\ThirdPartyNotices.txt, UTF-8). It's built in
// rather than installed beside the exe, so it can't go missing or collide with another tool's file.
#define IDR_THIRD_PARTY_NOTICES         301

// Next default values for new objects
// 
#ifdef APSTUDIO_INVOKED
#ifndef APSTUDIO_READONLY_SYMBOLS
#define _APS_NEXT_RESOURCE_VALUE        104
#define _APS_NEXT_COMMAND_VALUE         40001
#define _APS_NEXT_CONTROL_VALUE         1001
#define _APS_NEXT_SYMED_VALUE           104
#endif
#endif
