-- Which world room each original-client session is in (/session/join-room).
ALTER TABLE pm_sessions ADD COLUMN world_id TEXT;
CREATE INDEX IF NOT EXISTS pm_sessions_world ON pm_sessions(world_id);
