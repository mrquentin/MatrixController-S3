// The board limits text in bytes of UTF-8, which accented letters take more than one of
export function byteLength(text: string): number {
    return new TextEncoder().encode(text).length;
}

export function formatBytes(bytes: number): string {
    if (bytes >= 1024 * 1024) return `${(bytes / 1024 / 1024).toFixed(2)} MB`;
    return `${(bytes / 1024).toFixed(1)} KB`;
}

// 90 → "90 s", 300 → "5 min", 3600 → "1 h"
export function durationLabel(seconds: number): string {
    if (seconds % 3600 === 0) return `${seconds / 3600} h`;
    return seconds % 60 === 0 ? `${seconds / 60} min` : `${seconds} s`;
}

// "Paris, Berlin, Rome (CET/CEST)" → name "Paris, Berlin, Rome", detail "CET/CEST"
export function splitLabel(label: string): { name: string, detail: string } {
    const match = /^(.*?)\s*\(([^)]*)\)$/.exec(label);
    return match ? { name: match[1], detail: match[2] } : { name: label, detail: '' };
}
