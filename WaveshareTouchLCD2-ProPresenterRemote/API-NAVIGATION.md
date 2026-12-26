# ProPresenter 21.4 navigation on macOS

Observed with the local v1 HTTP API and the Show window. Other versions may behave differently. Paths below omit the `/v1` prefix. API indices start at zero.

**Active** identifies the triggered cue. **Focused** identifies what the operator is browsing. Read `presentation/slide_index` for the active cue and `presentation/focused` for the footer. For playlist context, compare the presentation destination of `playlist/active` with `playlist/focused`. Compare playlist and item UUIDs because the same presentation can occur twice.

| Request | Observed behaviour |
| --- | --- |
| `trigger/next`, `trigger/previous` | With a different song selected, Next started its first slide and Previous could start its last slide. With library focus, Next left the active playlist. |
| `presentation/active/next/trigger`, `presentation/active/previous/trigger` | Stepped the active song, preserving playlist identity and separate focus. Returned 404 at the song boundaries. |
| `presentation/active/{index}/trigger` | Jumped within the active song while another song stayed selected. |
| `presentation/focused/next/trigger` | Started the selected library presentation when focus was in the library. |
| `presentation/{uuid}/focus` | Selected the library copy and lost playlist focus. |
| `presentation/next/focus`, `presentation/previous/focus` | Browsed without firing. Followed the current context, including the library. In a playlist, Next skipped a header. |
| `playlist/focused/next/trigger` | Started the item after the focused item, even when the active song was elsewhere. |
| `playlist/{playlist_id}/{index}/trigger` | Started the specified occurrence. The previously selected row could remain focused. |
| `playlist/active/presentation/focus`, `presentation/active/focus` | Returned focus to the active entry without changing the cue. |

The 21.4 API definition has no direct focus-only route for a specific playlist row. Use the blue buttons for relative focus. The picker uses the original playlist index, checks the entry UUID before triggering, verifies the resulting active row, then calls `playlist/active/presentation/focus`. A 204 can precede the UI update. Read back the selection before continuing. Never automatically repeat a trigger.

## Explicit target selection

Next and Previous capture the selected mode at button press. Stay active uses `presentation/active/{next|previous}/trigger`. Follow focus uses `presentation/focused/{next|previous}/trigger`, so a change at the Mac can redirect a subsequent button press. The one-time start uses `presentation/focused/trigger` after a fresh focus check. The server resolves focus when it receives each command. No trigger is retried or redirected to a fallback endpoint.
