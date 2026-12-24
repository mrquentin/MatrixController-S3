// Draws an LED panel on a canvas, one round dot per pixel. Shared by the live view and the simulator.
const PITCH = 10;
const RADIUS = 4;
const BACKGROUND = '#08090b';
const UNLIT = '#191b20';

export interface LedOptions {
    // Turned by 180°
    flipped?: boolean;
    // Percent
    brightness?: number;
}

/** Sizes the canvas for the panel and draws it unlit. Returns a function that shows a frame: red, green
 *  and blue bytes, row by row from the top left. Only the dots that changed are drawn again. */
export function ledPanel(canvas: HTMLCanvasElement, width: number, height: number) {
    canvas.width = width * PITCH;
    canvas.height = height * PITCH;
    const ctx = canvas.getContext('2d', {alpha: false})!;
    const pixels = new Uint8Array(width * height * 3);
    const dots = new Path2D();
    for (let i = 0; i < width * height; i++) {
        const x = (i % width + .5) * PITCH;
        const y = (Math.floor(i / width) + .5) * PITCH;
        dots.moveTo(x + RADIUS, y);
        dots.arc(x, y, RADIUS, 0, Math.PI * 2);
    }
    ctx.fillStyle = BACKGROUND;
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    ctx.fillStyle = UNLIT;
    ctx.fill(dots);

    return (rgb: Uint8Array, {flipped = false, brightness = 100}: LedOptions = {}) => {
        for (let i = 0; i < pixels.length; i += 3) {
            const p = flipped ? pixels.length - i - 3 : i;
            const r = Math.round(rgb[p] * brightness / 100);
            const g = Math.round(rgb[p + 1] * brightness / 100);
            const b = Math.round(rgb[p + 2] * brightness / 100);
            if (pixels[i] === r && pixels[i + 1] === g && pixels[i + 2] === b) continue;
            pixels[i] = r;
            pixels[i + 1] = g;
            pixels[i + 2] = b;
            const x = i / 3 % width * PITCH;
            const y = Math.floor(i / 3 / width) * PITCH;
            ctx.fillStyle = BACKGROUND;
            ctx.fillRect(x, y, PITCH, PITCH);
            ctx.fillStyle = r || g || b ? `rgb(${r},${g},${b})` : UNLIT;
            ctx.beginPath();
            ctx.arc(x + PITCH / 2, y + PITCH / 2, RADIUS, 0, Math.PI * 2);
            ctx.fill();
        }
    };
}
