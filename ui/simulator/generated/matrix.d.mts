export default function createMatrix(): Promise<{
    HEAPU8: Uint8Array
    ccall(name: string, result: string | null, types: string[], args: string[]): string | null
    _frame(time: number, epoch: number, weather: number, flag: number, closed: boolean): number
}>
