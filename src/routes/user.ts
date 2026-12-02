// /user/register, /user/login - accounts with username + password; returns a bearer token.
import { ApiError, Ctx, body, createSession, hashPassword, json, now, publicUser, randomId, requireUser, setting, str, verifyPassword, User } from "../lib.js";

const USERNAME = /^[A-Za-z0-9_\-]{3,20}$/;

function platformOf(v: unknown): string {
  return v === "3ds" || v === "windows" ? v : "other";
}

export async function register(ctx: Ctx): Promise<Response> {
  const b = await body<{ username?: unknown; password?: unknown; platform?: unknown }>(ctx);
  const username = str(b.username, "username", 3, 20);
  if (!USERNAME.test(username)) throw new ApiError(400, "bad_username", "Use 3-20 letters, digits, _ or -.");
  const password = str(b.password, "password", 8, 128);
  const t = now();
  const id = randomId();
  try {
    await ctx.env.DB.prepare(
      `INSERT INTO users (id, username, password_hash, arena_energy, energy_updated, created_at, last_seen)
       VALUES (?, ?, ?, ?, ?, ?, ?)`
    )
      .bind(id, username, await hashPassword(password), setting(ctx.env, "ARENA_ENERGY_MAX"), t, t, t)
      .run();
  } catch (e) {
    if (String(e).includes("UNIQUE")) throw new ApiError(409, "username_taken", "That username is taken.");
    throw e;
  }
  // Every account starts with one empty active deck.
  await ctx.env.DB.prepare("INSERT INTO decks (user_id, slot, morty_ids, is_active) VALUES (?, 0, '[]', 1)").bind(id).run();
  const token = await createSession(ctx.env, id, platformOf(b.platform));
  const user = await ctx.env.DB.prepare("SELECT * FROM users WHERE id = ?").bind(id).first<User>();
  return json({ ok: true, token, user: publicUser(user!) }, 201);
}

export async function login(ctx: Ctx): Promise<Response> {
  const b = await body<{ username?: unknown; password?: unknown; platform?: unknown }>(ctx);
  const username = str(b.username, "username", 3, 20);
  const password = str(b.password, "password", 1, 128);
  const row = await ctx.env.DB.prepare("SELECT * FROM users WHERE username = ?").bind(username).first<User & { password_hash: string }>();
  if (!row || !(await verifyPassword(password, row.password_hash)))
    throw new ApiError(401, "bad_credentials", "Wrong username or password.");
  await ctx.env.DB.prepare("UPDATE users SET last_seen = ? WHERE id = ?").bind(now(), row.id).run();
  const token = await createSession(ctx.env, row.id, platformOf(b.platform));
  return json({ ok: true, token, user: publicUser(row) });
}

export async function logout(ctx: Ctx): Promise<Response> {
  const auth = ctx.req.headers.get("authorization") ?? "";
  const token = auth.replace(/^Bearer\s+/i, "");
  if (token) {
    const { sha256 } = await import("../lib.js");
    await ctx.env.DB.prepare("DELETE FROM sessions WHERE token_hash = ?").bind(await sha256(token)).run();
  }
  return json({ ok: true });
}

// Body: { password } - deletes the account and everything it owns (sessions, Mortys, decks, matches, rewards,
// offers, raid/tournament entries cascade). Other players' records keep the trade/match but lose the link.
export async function deleteAccount(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ password?: unknown }>(ctx);
  const password = str(b.password, "password", 1, 128);
  const row = await ctx.env.DB.prepare("SELECT password_hash FROM users WHERE id = ?").bind(u.id).first<{ password_hash: string }>();
  if (!row || !(await verifyPassword(password, row.password_hash)))
    throw new ApiError(401, "bad_credentials", "Wrong password.");
  await ctx.env.DB.batch([
    ctx.env.DB.prepare("UPDATE trade_offers SET accepted_by = NULL WHERE accepted_by = ?").bind(u.id),
    ctx.env.DB.prepare("UPDATE arena_matches SET opponent_id = NULL WHERE opponent_id = ?").bind(u.id),
    ctx.env.DB.prepare("DELETE FROM users WHERE id = ?").bind(u.id),
  ]);
  return json({ ok: true });
}
