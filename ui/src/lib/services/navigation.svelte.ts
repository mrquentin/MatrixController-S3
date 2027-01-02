// Where the browser is in its history: how many steps in, and what that step shows
interface Step {
    index: number;
    tab: string;
    // Opened from the tab's own page, null for that page itself
    page: string | null;
    // A dialog is a step too, so that going back closes it rather than the page under it
    dialog: boolean;
}

const START: Step = { index: 0, tab: 'apps', page: null, dialog: false };

// The open page, kept in the browser's history so that a phone's back gesture returns to the previous one
class Navigation {
    private step = $state.raw<Step>(START);
    // The step the browser is at. It goes back in its own time, step is ahead of it until then
    private at = 0;
    // The step it was told to go back to
    private target: number | null = null;
    // Opened while it was still going back
    private waiting: Step[] = [];
    // Closes the open dialog, or returns false if it has to stay
    private dismiss: (() => boolean) | null = null;
    // The browser already animated the last move, like iPhones do when swiping back
    animated = false;

    constructor() {
        const state = history.state as Step | null;
        // Reloading keeps the page
        if (typeof state?.tab === 'string' && typeof state.index === 'number') this.arrive(state);
        else history.replaceState(START, '');
        // Each page starts at the top, also when going back
        history.scrollRestoration = 'manual';
        window.addEventListener('popstate', event => this.moved(event.state ?? START, event.hasUAVisualTransition));
    }

    get tab(): string {
        return this.step.tab;
    }

    get page(): string | null {
        return this.step.page;
    }

    openTab(tab: string): void {
        if (tab !== this.tab) this.push({ tab, page: null, dialog: false });
    }

    open(page: string): void {
        this.push({ tab: this.tab, page, dialog: false });
    }

    // Back to the tab's own page, with any dialog on the open one
    close(): void {
        if (this.step.dialog) this.back({ dialog: false });
        if (this.page !== null) this.back({ page: null });
    }

    // dismiss: see above. Returns what to call once the dialog is closed, however that happened
    openDialog(dismiss: () => boolean): () => void {
        this.dismiss = dismiss;
        this.push({ tab: this.tab, page: this.page, dialog: true });
        return () => {
            if (this.dismiss !== dismiss) return;
            this.dismiss = null;
            if (this.step.dialog) this.back({ dialog: false });
        };
    }

    private push(to: Omit<Step, 'index'>): void {
        const step = { ...to, index: this.step.index + 1 };
        this.waiting.push(step);
        this.show(step);
        this.settle();
    }

    private back(to: Partial<Step>): void {
        this.waiting.pop();
        this.show({ ...this.step, ...to, index: this.step.index - 1 });
        this.settle();
    }

    private show(step: Step, animated = false): void {
        const samePage = step.tab === this.tab && step.page === this.page;
        this.step = step;
        if (samePage) return;
        this.animated = animated;
        window.scrollTo({ top: 0 });
    }

    // Brings the browser to the current step
    private settle(): void {
        if (this.target !== null) return;
        const base = this.step.index - this.waiting.length;
        if (this.at !== base) {
            this.target = base;
            history.go(base - this.at);
            return;
        }
        for (const step of this.waiting) history.pushState(step, '');
        this.waiting = [];
        this.at = this.step.index;
    }

    private moved(to: Step, animated: boolean): void {
        const asked = to.index === this.target;
        this.target = null;
        this.at = to.index;
        if (asked) {
            this.settle();
            return;
        }
        if (this.step.dialog && !to.dialog && this.dismiss) {
            if (!this.dismiss()) {
                this.waiting = [];
                this.settle();
                return;
            }
            this.dismiss = null;
        }
        this.arrive(to, animated);
    }

    // At a step the user went to
    private arrive(step: Step, animated = false): void {
        this.waiting = [];
        this.at = step.index;
        this.show(step, animated);
        // The dialog that was open there is gone
        if (step.dialog) this.back({ dialog: false });
    }
}

export const navigation = new Navigation();
