import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const app = readFileSync(new URL('../../src/ui/helio-app.js', import.meta.url), 'utf8');

function functionSource(name) {
    const match = new RegExp(`^function ${name}\\(`, 'm').exec(app);
    assert.ok(match, `${name} exists in helio-app.js`);
    return app.slice(match.index, app.indexOf('\n}', match.index) + 2);
}

const context = vm.createContext({});
vm.runInContext(['safeModeNotice', 'rebootHidden'].map(functionSource).join('\n'), context);
const { safeModeNotice, rebootHidden } = context;

const status = 'Safe mode: the power gave out 2 times in a row before the LEDs drew much. Connect a stronger supply or check the cable, then restart or replug';
const system = (cause) => ({ status, controls: [{ name: 'uptime', value: '0:00:12' },
    ...(cause ? [{ name: 'safeModeCause', value: cause }] : [])] });

test('a supply that gave out before the LEDs drew much is explained with the device status', () => {
    const notice = safeModeNotice(system('power'));
    assert.equal(notice.title, 'The power supply gave out');
    assert.equal(notice.text, status);
});

test('a crash loop is explained as one', () => {
    assert.equal(safeModeNotice(system('crash')).title, 'The device kept crashing');
});

test('a device running normally shows no warning', () => {
    assert.equal(safeModeNotice(system(null)), null);
    assert.equal(safeModeNotice(undefined), null);
});

test('a HELIO in safe mode shows the reboot button, its one way out without unplugging', () => {
    assert.equal(rebootHidden(true, 'ESP32-S3', true), false);
    assert.equal(rebootHidden(true, 'ESP32-S3', false), true);
});

test('the desktop build hides the reboot button in every mode, since its reboot exits the process', () => {
    assert.equal(rebootHidden(false, 'desktop', true), true);
    assert.equal(rebootHidden(false, 'ESP32-S3', false), false);
});
