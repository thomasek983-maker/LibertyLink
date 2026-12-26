#!/usr/bin/env python3
"""Static source regression for classic Windows account/anonymous directory separation.
Actual WinForms compilation and runtime HTTP behavior are separate acceptance steps.
"""
from pathlib import Path
root=Path(__file__).resolve().parents[1]
api=(root/'desktop/windows/CommunityPanel.cs').read_text(encoding="utf-8")
ui=(root/'desktop/windows/WindowsDashboard.cs').read_text(encoding="utf-8")
assert 'AllowAutoRedirect = false, UseCookies = false, UseProxy = false' in api
assert 'CommunityAuthenticatedRoute(string route) => route is "me" or "logout" or "logout-all" or "password" or "entry"' in api
assert 'origin != CommunityOrigin()' in api
assert 'if (token != null && CommunityAuthenticatedRoute(route))' in api
assert 'ONLINE · Entry closed' in ui
assert 'Directory refresh must not revoke the independent account session.' in ui
assert 'if (CommunityAuthenticatedRoute(route) && error is System.Net.Http.HttpRequestException' in ui
assert 'if (error is System.Net.Http.HttpRequestException { StatusCode: System.Net.HttpStatusCode.Unauthorized }) communitySession = null;' not in ui
print('Windows classic account source contract passed; native WinForms/live account acceptance separate.')
