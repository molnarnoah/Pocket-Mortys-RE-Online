-- Player positions in the shared world rooms. The original synced these over UDP; Workers can't, so the client
-- posts its tile position and polls the room (see /pm/session/position and /pm/session/room-users).
ALTER TABLE pm_sessions ADD COLUMN pos_x INTEGER;
ALTER TABLE pm_sessions ADD COLUMN pos_z INTEGER;
ALTER TABLE pm_sessions ADD COLUMN facing TEXT;
ALTER TABLE pm_sessions ADD COLUMN pos_at INTEGER;
