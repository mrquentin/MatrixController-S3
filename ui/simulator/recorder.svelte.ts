// Named explicitly because the browser's own default can be a container we have no extension for
const TYPES = ['video/webm', 'video/mp4']
const FPS = 30
// Firefox writes a file without a picture if it is stopped sooner after its first frame
const SHORTEST_MS = 200
// How long to wait for a first frame once asked to stop
const GIVE_UP_MS = 2000

/** Records the panel's canvas and hands the finished clip to `save` as an object URL and a file name. */
export class ClipRecorder {
    recording = $state(false)
    error = $state('')
    #save: (url: string, name: string) => void
    #video: MediaRecorder | null = null
    #stream: MediaStream | null = null
    #timer = 0
    #stopBy = Infinity

    constructor(save: (url: string, name: string) => void) {
        this.#save = save
    }

    toggle(canvas: HTMLCanvasElement) {
        // The timer stops the recorder, once the clip has a picture
        if (this.recording) this.#stopBy = Math.min(this.#stopBy, performance.now() + GIVE_UP_MS)
        else this.#start(canvas)
    }

    /** Drops an unfinished clip. */
    cancel() {
        if (this.#video) this.#video.onstop = this.#video.onerror = null
        this.#release()
    }

    #start(canvas: HTMLCanvasElement) {
        this.error = ''
        this.#stopBy = Infinity
        try {
            const mimeType = typeof MediaRecorder === 'undefined' ? undefined : TYPES.find(type => MediaRecorder.isTypeSupported(type))
            if (!mimeType || !canvas.captureStream) throw new Error("This browser can't record video.")
            this.#stream = canvas.captureStream(FPS)
            const video = this.#video = new MediaRecorder(this.#stream, {mimeType})
            const chunks: Blob[] = []
            let stoppableAt = Infinity
            // Browsers fire start when the first frame arrives, not when start() is called
            // (Chromium also fires it late, already inactive, for a recording that never got one)
            video.onstart = () => { if (video.state === 'recording') stoppableAt = performance.now() + SHORTEST_MS }
            video.ondataavailable = event => chunks.push(event.data)
            // The browser stops the recorder itself after an error. What was recorded until then is still saved
            video.onerror = event => this.error = `The recording stopped early. ${(event as ErrorEvent).error ?? ''}`
            video.onstop = () => {
                this.#release()
                const clip = new Blob(chunks, {type: video.mimeType})
                if (performance.now() < stoppableAt || !clip.size) {
                    this.error ||= 'The browser captured no picture.'
                    return
                }
                if (this.error) this.error += ' The clip until then was saved.'
                const url = URL.createObjectURL(clip)
                this.#save(url, video.mimeType.startsWith('video/mp4') ? 'clip.mp4' : 'clip.webm')
                setTimeout(() => URL.revokeObjectURL(url), 10000)
            }
            video.start()

            // The browser only captures a frame when something is painted, and a paused or still picture
            // paints nothing. Copying a pixel onto itself counts as painting without changing the picture.
            // requestFrame() doesn't help: Chromium and Firefox still wait for the next paint.
            const ctx = canvas.getContext('2d')!
            this.#timer = window.setInterval(() => {
                ctx.drawImage(canvas, 0, 0, 1, 1, 0, 0, 1, 1)
                if (this.#stopBy === Infinity || performance.now() < Math.min(stoppableAt, this.#stopBy)) return
                clearInterval(this.#timer)
                video.stop()
            }, 1000 / FPS)
            this.recording = true
        } catch (error) {
            this.#release()
            this.error = error instanceof Error ? error.message : String(error)
        }
    }

    #release() {
        clearInterval(this.#timer)
        this.#stream?.getTracks().forEach(track => track.stop())
        this.#stream = this.#video = null
        this.recording = false
    }
}
