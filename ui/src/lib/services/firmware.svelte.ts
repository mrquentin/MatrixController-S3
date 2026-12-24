// This page comes with the firmware, so once the board runs other firmware it needs that one's page

// Forms, each telling whether it has unsaved edits
const forms = new Set<() => boolean>();

// Keeps the page from reloading by itself while edited() is true. Returns what ends that, for
// the onMount of forms that don't outlive their page
export function trackEdits(edited: () => boolean): () => void {
    forms.add(edited);
    return () => forms.delete(edited);
}

export class FirmwareStore {
    // The board runs other firmware than this page came with
    changed = $state(false);
    reloading = false;
    // The version the board reported last
    current: string | undefined;
    // The uptime it reported last, and when that answer came in
    uptime: { seconds: number, at: number } | undefined;

    private loadedFrom: string | undefined;

    // Takes every version the board reports. Reloads the page when it changed, unless that loses edits
    seen(version: string, uptimeSeconds?: number): void {
        if (typeof uptimeSeconds === 'number') this.uptime = { seconds: uptimeSeconds, at: Date.now() };
        if (!version) return;
        this.loadedFrom ??= version;
        this.current = version;
        this.changed = version !== this.loadedFrom;
        if (this.changed && ![...forms].some(edited => edited())) this.reload();
    }

    reload(): void {
        if (this.reloading) return;
        this.reloading = true;
        location.reload();
    }
}

export const firmwareStore = new FirmwareStore();
