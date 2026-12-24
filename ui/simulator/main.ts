import {mount} from 'svelte'
import './simulator.css'
import Simulator from './Simulator.svelte'
import {initialize} from './bridge'

const target = document.getElementById('app')!
initialize().then(() => {
    target.replaceChildren()
    mount(Simulator, {target})
}).catch(error => {
    target.textContent = 'Could not start the simulator. Run npm run simulator from the repository root. ' + error
})
