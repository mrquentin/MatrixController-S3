export type ApiResponse<T> = {
    data: T | null;
    error: string | null;
    // HTTP status of a failed request, missing when the board didn't answer at all
    status?: number;
}

// The board answers every JSON route at once: WiFi scans and release checks run in the background.
// This leaves room for a weak signal and a busy board. Firmware uploads don't go through here
const TIMEOUT_MS = 10000;

// Error answers from the board look like {"result": "error", "details": "..."}
export function errorDetails(body: string, status: number): string {
    try {
        const details = JSON.parse(body)?.details;
        if (typeof details === 'string' && details) return details;
    } catch {
        // Not JSON
    }
    return `Server Error: ${status}`;
}

export async function apiRequest<T>(
    url: string,
    method: 'GET' | 'POST' = 'GET',
    body?: any,
    headers?: Record<string, string>
): Promise<ApiResponse<T>> {
    let status: number | undefined;
    try {
        const options: RequestInit = {
            method,
            headers: { 'Content-Type': 'application/json', ...headers },
            signal: AbortSignal.timeout(TIMEOUT_MS),
        }

        if (body) options.body = JSON.stringify(body);

        const response = await fetch(url, options);
        status = response.status;
        if (!response.ok) {
            return {data: null, error: errorDetails(await response.text(), status), status};
        }

        const data = await response.json();
        return {data, error: null};
    } catch (err) {
        const timedOut = err instanceof DOMException && err.name === 'TimeoutError';
        return {
            data: null,
            error: timedOut ? `The controller didn't answer within ${TIMEOUT_MS / 1000} seconds`
                : err instanceof Error ? err.message : "Network unreachable",
            status
        };
    }
}
