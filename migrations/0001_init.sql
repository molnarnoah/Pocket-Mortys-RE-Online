-- Pocket Mortys RE Online - initial schema.
-- Timestamps are Unix seconds (INTEGER). IDs are random hex strings made by the Worker.

CREATE TABLE IF NOT EXISTS users (
  id              TEXT PRIMARY KEY,
  username        TEXT NOT NULL UNIQUE COLLATE NOCASE,
  password_hash   TEXT NOT NULL,          -- PBKDF2-SHA256, "iterations$saltHex$hashHex"
  avatar_id       TEXT NOT NULL DEFAULT 'PlayerAvatarRick',
  coins           INTEGER NOT NULL DEFAULT 0,
  coupons         INTEGER NOT NULL DEFAULT 0,
  rating          INTEGER NOT NULL DEFAULT 1000,  -- arena rating (Elo)
  wins            INTEGER NOT NULL DEFAULT 0,
  losses          INTEGER NOT NULL DEFAULT 0,
  arena_energy    INTEGER NOT NULL DEFAULT 5,
  energy_updated  INTEGER NOT NULL,
  created_at      INTEGER NOT NULL,
  last_seen       INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS sessions (
  token_hash  TEXT PRIMARY KEY,            -- SHA-256 of the bearer token
  user_id     TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  platform    TEXT NOT NULL DEFAULT 'windows',  -- windows | 3ds | other
  created_at  INTEGER NOT NULL,
  expires_at  INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS sessions_user ON sessions(user_id);

-- Mortys a player owns online (uploaded from / synced with the client).
CREATE TABLE IF NOT EXISTS owned_mortys (
  id          TEXT PRIMARY KEY,
  user_id     TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  morty_id    TEXT NOT NULL,               -- MortyInfo id, e.g. "MortyDefault"
  level       INTEGER NOT NULL DEFAULT 5,
  xp          INTEGER NOT NULL DEFAULT 0,
  data        TEXT NOT NULL DEFAULT '{}',  -- JSON: attacks, IVs/EVs, stats as the client sends them
  locked      INTEGER NOT NULL DEFAULT 0,  -- 1 = in a trade offer, can't be moved
  created_at  INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS owned_mortys_user ON owned_mortys(user_id);

CREATE TABLE IF NOT EXISTS decks (
  user_id     TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  slot        INTEGER NOT NULL,            -- 0..n
  morty_ids   TEXT NOT NULL DEFAULT '[]',  -- JSON array of owned_mortys.id (max 5)
  is_active   INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (user_id, slot)
);

-- Arena: each ranked match is issued by the server and can be reported once.
CREATE TABLE IF NOT EXISTS arena_matches (
  id            TEXT PRIMARY KEY,
  user_id       TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  opponent_id   TEXT,                       -- NULL for a bot match
  opponent_deck TEXT NOT NULL,              -- JSON snapshot handed to the client
  is_bot        INTEGER NOT NULL DEFAULT 0,
  result        TEXT,                       -- NULL until reported: win | loss
  rating_delta  INTEGER,
  created_at    INTEGER NOT NULL,
  reported_at   INTEGER
);
CREATE INDEX IF NOT EXISTS arena_matches_user ON arena_matches(user_id, created_at);

CREATE TABLE IF NOT EXISTS arena_rewards (
  id          TEXT PRIMARY KEY,
  user_id     TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  kind        TEXT NOT NULL,               -- coins | coupons | item
  item_id     TEXT,
  amount      INTEGER NOT NULL,
  reason      TEXT NOT NULL,
  claimed_at  INTEGER,
  created_at  INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS arena_rewards_user ON arena_rewards(user_id, claimed_at);

-- Trading: an offer puts one owned Morty up and names the Morty id wanted in return.
CREATE TABLE IF NOT EXISTS trade_offers (
  id              TEXT PRIMARY KEY,
  user_id         TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  owned_morty_id  TEXT NOT NULL REFERENCES owned_mortys(id) ON DELETE CASCADE,
  wanted_morty_id TEXT,                    -- MortyInfo id wanted, NULL = any
  min_level       INTEGER NOT NULL DEFAULT 1,
  status          TEXT NOT NULL DEFAULT 'open', -- open | completed | cancelled
  accepted_by     TEXT REFERENCES users(id),
  accepted_morty  TEXT,
  created_at      INTEGER NOT NULL,
  completed_at    INTEGER
);
CREATE INDEX IF NOT EXISTS trade_offers_open ON trade_offers(status, wanted_morty_id);

-- Raid bosses: one shared HP pool per event; players add damage.
CREATE TABLE IF NOT EXISTS raid_events (
  id          TEXT PRIMARY KEY,
  boss_morty  TEXT NOT NULL,
  boss_level  INTEGER NOT NULL,
  max_hp      INTEGER NOT NULL,
  hp          INTEGER NOT NULL,
  starts_at   INTEGER NOT NULL,
  ends_at     INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS raid_contributions (
  raid_id   TEXT NOT NULL REFERENCES raid_events(id) ON DELETE CASCADE,
  user_id   TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  damage    INTEGER NOT NULL DEFAULT 0,
  attempts  INTEGER NOT NULL DEFAULT 0,
  claimed   INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (raid_id, user_id)
);

-- Tournaments ("events"/brackets): a timed ladder; score = wins in the event window.
CREATE TABLE IF NOT EXISTS tournaments (
  id          TEXT PRIMARY KEY,
  name        TEXT NOT NULL,
  starts_at   INTEGER NOT NULL,
  ends_at     INTEGER NOT NULL,
  rules       TEXT NOT NULL DEFAULT '{}'   -- JSON: level cap, allowed elements, ...
);

CREATE TABLE IF NOT EXISTS tournament_entries (
  tournament_id TEXT NOT NULL REFERENCES tournaments(id) ON DELETE CASCADE,
  user_id       TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  score         INTEGER NOT NULL DEFAULT 0,
  wins          INTEGER NOT NULL DEFAULT 0,
  losses        INTEGER NOT NULL DEFAULT 0,
  claimed       INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (tournament_id, user_id)
);
