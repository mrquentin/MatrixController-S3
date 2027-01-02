import {fade, fly} from "svelte/transition";
import {prefersReducedMotion} from "svelte/motion";
import {navigation} from "$lib/services/navigation.svelte";

// Short cross-fade used for content changes; collapses to nothing with reduced motion
export const FADE_MS = 180;

// Pushed views slide in from the trailing edge (1); going back brings the list in from the leading edge (-1)
export function push(node: Element, { direction }: { direction: 1 | -1 }) {
    if (navigation.animated) return { duration: 0 };
    return prefersReducedMotion.current
        ? fade(node, { duration: FADE_MS })
        : fly(node, { x: 24 * direction, duration: 260, opacity: 0 });
}
