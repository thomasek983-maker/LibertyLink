// SPDX-License-Identifier: GPL-3.0-only
// Test-only cleanup: Windows cannot unlink a database with live handles.
const stacks = new WeakMap();
export function cleanup(t, action) {
  let stack = stacks.get(t);
  if (!stack) {
    stack = [];
    stacks.set(t, stack);
    t.after(async () => {
      const errors = [];
      while (stack.length) {
        try {
          await stack.pop()();
        } catch (error) {
          errors.push(error);
        }
      }
      if (errors.length) throw new AggregateError(errors, 'Fixture cleanup failed');
    });
  }
  stack.push(action);
}
export function trackServer(t, server) {
  let closing;
  const close = () => closing ??= new Promise((resolve, reject) => {
    server.close(error => error ? reject(error) : resolve());
    server.closeAllConnections();
  });
  cleanup(t, close);
  return close;
}
