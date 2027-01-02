export interface SystemStatus {
    cpuFreqMHz: number;
    chipModel: string;
    memoryFreeHeap: number;
    memoryMaxBlock: number;
    memoryMinFreeHeap: number;
    psramFree: number;
    psramSize: number;
    // 0 until measured, and while the apps aren't drawing (e.g. during an update)
    frameRate: number;
    // Longest time between two frames in the last few seconds
    slowestFrameMs: number;
    wifiConnected: boolean;
    // The rest of wifi* only while connected
    wifiChannel?: number;
    wifiGatewayIp?: string;
    wifiIp?: string;
    wifiMACAddress?: string;
    wifiMDNSName?: string;
    wifiQuality?: number;
    wifiRssi?: number;
    uptimeSeconds: number;
    // Why the chip last restarted, e.g. "POWER_ON", "BROWNOUT"
    resetReason: string;
    // A restart nobody asked for: crash, hang or power dip
    resetFault: boolean;
    firmwareVersion: string;
    storage: StorageStatus;
    orientation: OrientationStatus;
}

// GET /api/system/log. Positions count the bytes since the board started
export interface BoardLog {
    // Another number for every start
    boot: number;
    from: number;
    end: number;
    text: string;
}

// One of GET /api/system/resets, see ResetHistory on the board. After a power cut only the first two are known
export interface BoardReset {
    reason: string;
    fault: boolean;
    // The rest is about the time before it
    ranSeconds?: number;
    // Unix time
    time?: number;
    version?: string;
    app?: string;
    note?: string;
    heapFree?: number;
    heapLowest?: number;
    heapLargest?: number;
    crash?: { what: string, task: string, otherTask: string, core: number, backtrace: string[] };
    log?: string;
}

// Whether the board can keep its settings, see Storage::Status on the board
export type StorageStatus = 'ok' | 'badFile' | 'incomplete' | 'damaged' | 'unavailable' | 'replacing';

// Which way up the panel is shown, and the accelerometer reading behind it
export interface OrientationStatus {
    // Whether the board's accelerometer answered at boot
    sensor: boolean;
    mode: OrientationMode;
    upsideDown: boolean;
    // Latest reading in g, only with a sensor. The axis pointing up reads about +1
    x?: number;
    y?: number;
    z?: number;
}

// Landscape only: auto follows the accelerometer, the others keep one way up
export type OrientationMode = 'auto' | 'upright' | 'upsideDown';

export interface DisplayConfig {
    brightness: number;
    doubleBuffer: boolean;
    orientation: OrientationMode;
}

export interface SystemConfig {
    debug: boolean;
    display: DisplayConfig;
    // POSIX TZ string, see TIMEZONES in config.ts
    timezone: string;
}

// The panel's fixed size, and what the board accepts for the display settings
export interface ConfigLimits {
    panelWidth: number;
    panelHeight: number;
    maxBrightness: number;
}

// GET /api/system/config, see Config::describe on the board
export interface ConfigState {
    config: SystemConfig;
    limits: ConfigLimits;
}

// GET /api/system/update, see FirmwareUpdate::describe on the board
export interface UpdateStatus {
    version: string;
    // App slot running now, "ota_0" or "ota_1"
    slot: string;
    // Freshly updated and not accepted yet: a crash or power loss now goes back to the previous version
    onProbation: boolean;
    // How long a fresh update stays on probation
    probationSeconds: number;
    // The last update didn't start properly and the board went back to this version
    rolledBack: boolean;
    state: 'idle' | 'running' | 'installed' | 'failed';
    source: 'upload' | 'network' | 'release' | null;
    // The update replaces the file system rather than the firmware (PlatformIO uploadfs)
    files: boolean;
    written: number;
    // 0 when unknown
    size: number;
    // Largest image that fits the app slot
    maxSize: number;
    error?: string;
    passwordSet: boolean;
    passwordMinLength: number;
    passwordMaxLength: number;
    networkUpload: { listening: boolean, port: number, restartNeeded: boolean };
    // null when the firmware was built without a release repository
    release: ReleaseStatus | null;
}

export interface ReleaseStatus {
    repo: string;
    // How often the board looks for a new release by itself
    checkIntervalHours: number;
    busy: boolean;
    job: 'check' | 'install';
    // Present once a check found a release
    latest?: string;
    publishedAt?: string;
    // Newer than the running firmware
    updateAvailable?: boolean;
    checkedSecondsAgo?: number;
    error?: string;
}

// GET /api/system/wifi
export interface WifiState {
    ssid: string;
    // The address the board answers to on its network, e.g. "matrixcontroller.local"
    hostname: string;
}

export interface WifiNetwork {
    ssid: string;
    // 0-100, from the signal strength
    quality: number;
    secure: boolean;
}

// One setting of an app, as described by the firmware's AppSettings
export type AppField = { key: string; label: string } & (
    | { type: 'text'; maxLength: number }
    | { type: 'number'; min: number; max: number }
    | { type: 'bool' }
    | { type: 'color' }
    | { type: 'select'; options: { value: string; label: string }[] }
);

export type AppConfig = Record<string, string | number | boolean>;

export interface AppInfo {
    id: string;
    name: string;
    schema: AppField[];
    config: AppConfig;
    // Missing for the apps that are part of the firmware
    package?: AppPackage;
}

// What an app may reach on the network
export interface AppPermissions {
    hosts: string[];
    // The setting with the address of a device on the local network, or empty
    lan: string;
}

export interface AppPackage {
    version: string;
    description: string;
    icon: string;
    tint: string;
    // The repository it came from ("owner/name"), empty when it was a file
    source: string;
    permissions: AppPermissions;
    // The version before the last update, if it's still there to go back to
    previousVersion?: string;
    // Why it has stopped
    problem?: string;
}

// GET /api/apps/catalog, see AppCatalog::describe on the board
export interface Catalog {
    // Looking up the apps, or installing one
    busy: boolean;
    installing?: string;
    // Why the last install failed
    error?: string;
    repositories: CatalogRepository[];
}

export interface CatalogRepository {
    name: string;
    official: boolean;
    error?: string;
    // Missing until its apps were looked up
    checkedSecondsAgo?: number;
    apps: CatalogApp[];
}

export interface CatalogApp {
    id: string;
    name: string;
    description: string;
    icon: string;
    tint: string;
    // The newest that this firmware runs, null when it needs newer firmware
    version: string | null;
    size?: number;
    sha256?: string;
    permissions?: AppPermissions;
}

// An app's place in the rotation, and how long it stays on the panel
export interface RotationTurn {
    id: string;
    seconds: number;
}

// Apps that take turns on the panel, in this order
export interface AppRotation {
    enabled: boolean;
    apps: RotationTurn[];
}

// GET /api/apps/active: what changes by itself during a rotation
export interface ActiveApp {
    active: string | null;
    rotating: boolean;
}

export interface AppsState {
    active: string | null;
    rotation: AppRotation;
    apps: AppInfo[];
}
