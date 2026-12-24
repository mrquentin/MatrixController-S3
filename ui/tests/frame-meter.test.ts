import {expect, it} from 'vitest';
import {FrameMeter} from '../simulator/frame-meter';

// Draws a frame every stepMs, and returns the last figures reported
function draw(meter: FrameMeter, from: number, to: number, stepMs: number, renderMs: number) {
    let latest = null;
    for (let now = from; now <= to; now += stepMs) latest = meter.frame(now, renderMs) ?? latest;
    return latest;
}

it('reports the frame rate and render time once a second', () => {
    const meter = new FrameMeter();
    expect(draw(meter, 0, 980, 20, 3)).toBeNull();
    expect(meter.frame(1000, 3)).toEqual({framesPerSecond: 50, renderMs: 3});
    expect(draw(meter, 1025, 2000, 25, 5)).toEqual({framesPerSecond: 40, renderMs: 5});
});

it('starts over after a pause instead of reporting a slow second', () => {
    const meter = new FrameMeter();
    draw(meter, 0, 500, 20, 3);
    expect(meter.frame(60_000, 3)).toBeNull();
    expect(draw(meter, 60_020, 61_000, 20, 3)?.framesPerSecond).toBe(50);
});
