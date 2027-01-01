export default function createMatrix(): Promise<{
    HEAPU8: Uint8Array
    ccall(name: string, result: string | null, types: string[], args: unknown[]): string | null
    _malloc(size: number): number
    _setFaults(latency: number, weather: number, race: number, storage: number): void
    _setTemperature(celsius: number): void
    _frame(time: number, epoch: number, weather: number, flag: number, closed: boolean): number
    _setWifi(network: number, phoneJoined: boolean): void
    _setAccelerometer(present: boolean, x: number, y: number, z: number): void
    _runBoard(time: number): void
    _boardState(): number
    _boardMillis(): number
    _boardPixels(): number
    _rtcMemory(): number
    _rtcMemorySize(): number
    _orient(time: number): void
    _selectF1Session(session: number, state: number): void
    _playF1Recording(): void
    recordedReply(epoch: number): string
    /** Answers a request of the F1 app about the season as JSON, or gives "" for the sample answer. */
    seasonReply?(url: string): string
}>
