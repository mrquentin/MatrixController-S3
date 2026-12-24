import {memoryBytes} from './bridge'
import {FrameMeter} from './frame-meter'

const meter = new FrameMeter()

// What this browser manages, once a second. Says nothing about a board
export const browser = $state({framesPerSecond: 0, renderMs: 0, memoryBytes: 0})

/** Wraps the simulator's draw function to time every frame it draws */
export function measured<A extends unknown[]>(draw: (...args: A) => void) {
    return (...args: A) => {
        const start = performance.now()
        draw(...args)
        const figures = meter.frame(start, performance.now() - start)
        if (figures) Object.assign(browser, figures, {memoryBytes: memoryBytes()})
    }
}
