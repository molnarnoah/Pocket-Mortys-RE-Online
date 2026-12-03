-- Multiplayer player progress for /session/player-details (MPPlayerData / MPUserData): XP drives the level.
ALTER TABLE users ADD COLUMN mp_xp INTEGER NOT NULL DEFAULT 0;
ALTER TABLE users ADD COLUMN mp_streak INTEGER NOT NULL DEFAULT 0;
