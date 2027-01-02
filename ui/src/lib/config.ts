import type {StorageStatus} from "$lib/interfaces";

export const ENDPOINTS = {
    SYSTEM_STATUS:    '/api/system/status',
    LOG:              '/api/system/log',
    RESETS:           '/api/system/resets',
    REPORT:           '/api/system/report',
    PANEL:            '/api/system/panel',
    SYSTEM_CONFIG:    '/api/system/config',
    WIFI:             '/api/system/wifi',
    WIFI_SCAN:        '/api/system/wifi/scan',
    WIFI_FORGET:      '/api/system/wifi/forget',
    RESTART:          '/api/system/restart',
    UPDATE:           '/api/system/update',
    UPDATE_VERIFY:    '/api/system/update/verify',
    UPDATE_PASSWORD:  '/api/system/update/password',
    RELEASE_CHECK:    '/api/system/update/release/check',
    RELEASE_INSTALL:  '/api/system/update/release/install',
    APPS:             '/api/apps',
    APP_ACTIVE:       '/api/apps/active',
    APP_ROTATION:     '/api/apps/rotation',
    APP_CONFIG:       '/api/apps/config',
    APP_CATALOG:      '/api/apps/catalog',
    CATALOG_REFRESH:  '/api/apps/catalog/refresh',
    CATALOG_INSTALL:  '/api/apps/catalog/install',
    REPOSITORY_ADD:   '/api/apps/repositories/add',
    REPOSITORY_REMOVE: '/api/apps/repositories/remove',
    APP_REMOVE:       '/api/apps/remove',
    APP_ROLLBACK:     '/api/apps/rollback',
    APP_UPLOAD:       '/api/apps/upload',
    WEB_SOCKET:       '/ws',
}

// Requests that update the firmware or install apps carry the update password in this header
export const UPDATE_PASSWORD_HEADER = 'X-Update-Password';

// The board needs POSIX TZ strings, which include the daylight saving rules
export const TIMEZONES = [
    {label: 'UTC', value: 'UTC0'},
    {label: 'London (GMT/BST)', value: 'GMT0BST,M3.5.0/1,M10.5.0'},
    {label: 'Paris, Berlin, Rome (CET/CEST)', value: 'CET-1CEST,M3.5.0,M10.5.0/3'},
    {label: 'Helsinki, Athens (EET/EEST)', value: 'EET-2EEST,M3.5.0/3,M10.5.0/4'},
    {label: 'New York (EST/EDT)', value: 'EST5EDT,M3.2.0,M11.1.0'},
    {label: 'Chicago (CST/CDT)', value: 'CST6CDT,M3.2.0,M11.1.0'},
    {label: 'Denver (MST/MDT)', value: 'MST7MDT,M3.2.0,M11.1.0'},
    {label: 'Los Angeles (PST/PDT)', value: 'PST8PDT,M3.2.0,M11.1.0'},
    {label: 'Tokyo (JST)', value: 'JST-9'},
    {label: 'Sydney (AEST/AEDT)', value: 'AEST-10AEDT,M10.1.0,M4.1.0/3'},
];

// What's wrong with the board's storage and how to get it working again. See "Settings storage" in README.md
export const STORAGE_PROBLEMS: Record<Exclude<StorageStatus, 'ok'>, {title: string, message: string}> = {
    badFile: {
        title: 'Some settings were reset',
        message: 'A settings file couldn\'t be read, so the settings in it are back to their defaults. The unreadable file '
            + 'is kept on the controller. Check your settings and apps, and set them again.',
    },
    incomplete: {
        title: 'A files upload didn\'t finish',
        message: 'Saved settings may be gone after the next restart. Run the upload again from PlatformIO, '
            + 'or change and save one setting under Settings and one in an app.',
    },
    damaged: {
        title: 'Settings can\'t be read or saved',
        message: 'The files on the controller can\'t be opened, so changes are lost at the next restart. Restart the controller first. If this '
            + 'stays, run "pio run -t uploadfs" over USB or "pio run -e ota -t uploadfs" over WiFi. That resets the '
            + 'panel and app settings; the WiFi network and update password are kept.',
    },
    unavailable: {
        title: 'Settings can\'t be read or saved',
        message: 'The storage can\'t be opened, so changes are lost at the next restart. Restart the controller first. '
            + 'If this stays, run "pio run -t uploadfs" over USB or "pio run -e ota -t uploadfs" over WiFi. That resets the '
            + 'panel and app settings; the WiFi network and update password are kept. If that doesn\'t help either, flash the '
            + 'firmware again over USB with "pio run -t upload".',
    },
    replacing: {
        title: 'The files are being replaced',
        message: 'Changes can\'t be saved until the controller has restarted.',
    },
};

export const ORIENTATION_LABELS = { auto: 'Auto', upright: 'Upright', upsideDown: 'Flipped' } as const;
