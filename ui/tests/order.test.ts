import {expect, it} from 'vitest';
import {inOrder} from '../src/lib/order';

it('drops an answer that a newer one overtook, but not one that is merely slow', async () => {
    const loads = inOrder();
    const answers: ((value: string) => void)[] = [];
    const request = () => loads(new Promise<string>(resolve => answers.push(resolve)));
    const [first, second, third] = [request(), request(), request()];
    answers[1]('second');
    expect(await second).toBe('second');
    answers[0]('first');
    expect(await first).toBeNull();
    answers[2]('third');
    expect(await third).toBe('third');
});
