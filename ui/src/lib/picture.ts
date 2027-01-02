import type {PanelFrame} from "./mirror";

// Same as --color-panel in app.css for the background
const DARK = { background: '#08090a', unlit: '#16181a' };
const LIGHT = { background: '#f0f1f3', unlit: '#e0e3e6' };
// Smaller than this on the page, unlit LEDs and round ones only blur the picture
const DETAILED_FROM_PX = 6;

/** An LED's color on a light page: bright and dark swapped so that white shows, with the hue it had. Vivid
 *  colors also get darker, or yellow and cyan would hardly show */
export function onLight(r: number, g: number, b: number): [number, number, number] {
    const max = Math.max(r, g, b);
    const min = Math.min(r, g, b);
    const shade = 1 - 0.3 * (max - min) / 255;
    const turn = (value: number) => Math.round((value + 255 - max - min) * shade);
    return [turn(r), turn(g), turn(b)];
}

/** Draws a picture of the panel, as wide as fits in the given CSS pixels. Every LED gets the same whole number
 *  of screen pixels, as scaling draws a pattern over the picture, unless that leaves much of the room empty */
export function drawPicture(canvas: HTMLCanvasElement, { width, height, rgb }: PanelFrame, room: number, light: boolean) {
    const ratio = window.devicePixelRatio || 1;
    const fitting = room * ratio / width;
    const size = Math.floor(fitting) < 0.8 * fitting ? Math.ceil(fitting) : Math.floor(fitting);
    const detailed = size / ratio >= DETAILED_FROM_PX;
    const colors = light ? LIGHT : DARK;
    canvas.width = width * size;
    canvas.height = height * size;
    canvas.style.width = `${Math.min(room, canvas.width / ratio)}px`;

    const ctx = canvas.getContext('2d', { alpha: false })!;
    ctx.fillStyle = colors.background;
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    const gap = size > 3 ? 1 : 0;
    for (let i = 0; i < width * height; i++) {
        const [r, g, b] = rgb.subarray(i * 3, i * 3 + 3);
        const lit = r || g || b;
        if (!lit && !detailed) continue;
        ctx.fillStyle = !lit ? colors.unlit : `rgb(${light ? onLight(r, g, b) : [r, g, b]})`;
        const x = i % width * size;
        const y = Math.floor(i / width) * size;
        if (detailed) {
            ctx.beginPath();
            ctx.arc(x + size / 2, y + size / 2, size * 0.42, 0, Math.PI * 2);
            ctx.fill();
        } else ctx.fillRect(x, y, size - gap, size - gap);
    }
}
