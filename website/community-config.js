// Activate the reviewed API only on the canonical account page. A fork or
// downloaded copy must never forward a player's password to the live service.
// Empty on localhost so the documented disposable same-origin fixture still works.
window.LIBERTYLINK_COMMUNITY_API_ORIGIN =
  location.origin === 'https://thomasek983-maker.github.io' &&
  location.pathname === '/LibertyLink/community.html'
    ? 'https://144.24.204.196' : '';
