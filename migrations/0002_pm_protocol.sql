-- Original-client protocol (/pm/*). The original game logs in with a device secret instead of a password:
-- /user/register hands one out, /user/login trades it for a session event-stream URL. Secrets map onto the
-- normal users table, so an account is the same player on both APIs.
CREATE TABLE IF NOT EXISTS pm_secrets (
  secret_hash  TEXT PRIMARY KEY,                  -- SHA-256 of the secret
  user_id      TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  created_at   INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS pm_secrets_user ON pm_secrets(user_id);

CREATE TABLE IF NOT EXISTS pm_sessions (
  session_id   TEXT PRIMARY KEY,
  user_id      TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  state        TEXT NOT NULL DEFAULT 'DEFAULT',   -- /session/state (what screen the player is on)
  created_at   INTEGER NOT NULL,
  last_ping    INTEGER NOT NULL,
  expires_at   INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS pm_sessions_user ON pm_sessions(user_id);
