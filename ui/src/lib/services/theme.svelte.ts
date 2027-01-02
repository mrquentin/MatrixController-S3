import {MediaQuery} from "svelte/reactivity";

export type ThemeMode = 'system' | 'light' | 'dark';

const THEME_KEY = 'theme';
const ACCENT_KEY = 'accent';

/** The accent colors to choose from, as OKLCH hues. app.css makes the shades for light and dark of them */
export const ACCENTS = [
    { name: 'Orange', hue: 40 },
    { name: 'Green', hue: 150 },
    { name: 'Teal', hue: 200 },
    { name: 'Blue', hue: 255 },
    { name: 'Violet', hue: 295 },
    { name: 'Pink', hue: 355 },
];

const systemDark = new MediaQuery('(prefers-color-scheme: dark)');

class ThemeStore {
    mode = $state<ThemeMode>('system');
    hue = $state(ACCENTS[0].hue);

    get dark(): boolean {
        return this.mode === 'system' ? systemDark.current : this.mode === 'dark';
    }

    init(): void {
        const mode = localStorage.getItem(THEME_KEY);
        if (mode === 'light' || mode === 'dark') this.mode = mode;
        const hue = Number(localStorage.getItem(ACCENT_KEY));
        if (ACCENTS.some(accent => accent.hue === hue)) this.hue = hue;
        this.apply();
    }

    set(mode: ThemeMode): void {
        this.mode = mode;
        if (mode === 'system') localStorage.removeItem(THEME_KEY);
        else localStorage.setItem(THEME_KEY, mode);
        this.apply();
    }

    setAccent(hue: number): void {
        this.hue = hue;
        localStorage.setItem(ACCENT_KEY, String(hue));
        this.apply();
    }

    // Without a data-theme, the page follows the system
    private apply(): void {
        const root = document.documentElement;
        if (this.mode === 'system') root.removeAttribute('data-theme');
        else root.setAttribute('data-theme', this.mode);
        root.style.setProperty('--hue', String(this.hue));
    }
}

export const themeStore = new ThemeStore();
