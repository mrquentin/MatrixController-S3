export default function createMatrix(): Promise<{
    HEAPU8: Uint8Array
    ccall(name: string, result: string | null, types: string[], args: string[]): string | null
    _setFaults(latency: number, weather: number, race: number, storage: number): void
    _frame(time: number, epoch: number, weather: number, flag: number, closed: boolean): number
}>
