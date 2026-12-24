const WIDTH = 128

/** The frame as text, one character per LED and a colour legend, so that a failure shows a readable diff. */
export function picture(frame: Uint8Array) {
    const colors = new Map([['#000000', '.']])
    let leds = ''
    for (let i = 0; i < frame.length; i += 3) {
        const color = '#' + Buffer.from(frame.subarray(i, i + 3)).toString('hex')
        if (!colors.has(color)) colors.set(color, String.fromCharCode(64 + colors.size))
        leds += colors.get(color)
        if (i / 3 % WIDTH === WIDTH - 1) leds += '\n'
    }
    return [...colors].map(([color, letter]) => `${letter} ${color}\n`).join('') + '\n' + leds
}
