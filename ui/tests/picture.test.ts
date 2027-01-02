import {expect, it} from 'vitest';
import {onLight} from '../src/lib/picture';

it.each([
    { name: 'white turns black', led: [255, 255, 255], page: [0, 0, 0] },
    { name: 'dim gray turns light', led: [40, 40, 40], page: [215, 215, 215] },
    { name: 'cyan stays cyan, but darker', led: [0, 255, 255], page: [0, 179, 179] },
] as const)('on a light page, $name', ({ led: [r, g, b], page }) => {
    expect(onLight(r, g, b)).toEqual(page);
});
