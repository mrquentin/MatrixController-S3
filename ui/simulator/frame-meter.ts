const WINDOW_MS = 1000

/** Frames per second and the average time to render one, both over about a second */
export class FrameMeter {
    private windowStart = -Infinity
    private last = -Infinity
    private frames = 0
    private rendering = 0

    /** Counts a frame, times in milliseconds. Returns new figures about once a second, otherwise null */
    frame(start: number, renderMs: number) {
        // The browser stops drawing in a hidden tab: that's no slow frame, so measure from here again
        if (start - this.last > WINDOW_MS) {
            this.restart(start)
            return null
        }
        this.last = start
        this.frames++
        this.rendering += renderMs
        const elapsed = start - this.windowStart
        if (elapsed < WINDOW_MS) return null
        const figures = {framesPerSecond: this.frames * 1000 / elapsed, renderMs: this.rendering / this.frames}
        this.restart(start)
        return figures
    }

    private restart(now: number) {
        this.windowStart = this.last = now
        this.frames = this.rendering = 0
    }
}
