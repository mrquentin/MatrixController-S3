// For everything that loads the same thing. Answers can overtake each other: one that comes in after the
// answer to a newer request gives null, whether it's data or an error. An older one that comes in first
// still counts, or a slow board that is asked every second would never get a word in
export function inOrder(): <T>(request: Promise<T>) => Promise<T | null> {
    let asked = 0;
    let answered = 0;
    return async request => {
        const number = ++asked;
        const response = await request;
        if (number < answered) return null;
        answered = number;
        return response;
    };
}
