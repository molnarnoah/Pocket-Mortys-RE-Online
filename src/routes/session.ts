// /session/* - the player's online profile: state, owned Mortys, decks.
import { ApiError, Ctx, body, int, json, now, ok, publicUser, randomId, requireUser, str } from "../lib.js";

const MAX_OWNED = 500;
const MAX_DECK = 5;
const MAX_DECK_SLOTS = 5;

export async function state(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const mortys = await ctx.env.DB.prepare(
    "SELECT id, morty_id, level, xp, data, locked FROM owned_mortys WHERE user_id = ? ORDER BY created_at"
  ).bind(u.id).all();
  const decks = await ctx.env.DB.prepare("SELECT slot, morty_ids, is_active FROM decks WHERE user_id = ? ORDER BY slot")
    .bind(u.id).all();
  return json({
    ok: true,
    serverTime: now(),
    user: publicUser(u),
    ownedMortys: mortys.results.map((m: any) => ({
      id: m.id, mortyId: m.morty_id, level: m.level, xp: m.xp, data: JSON.parse(m.data), locked: !!m.locked,
    })),
    decks: decks.results.map((d: any) => ({ slot: d.slot, mortyIds: JSON.parse(d.morty_ids), active: !!d.is_active })),
  });
}

// Upload Mortys from the client's save (the original game kept multiplayer Mortys server-side; here the client
// registers the ones it wants to use online). Body: { mortys: [{ mortyId, level, xp, data }] }
export async function uploadMortys(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ mortys?: unknown }>(ctx);
  if (!Array.isArray(b.mortys) || b.mortys.length === 0 || b.mortys.length > 50)
    throw new ApiError(400, "bad_field", "mortys must be a list of 1-50 Mortys.");
  const count = await ctx.env.DB.prepare("SELECT COUNT(*) AS n FROM owned_mortys WHERE user_id = ?").bind(u.id).first<{ n: number }>();
  if ((count?.n ?? 0) + b.mortys.length > MAX_OWNED) throw new ApiError(409, "storage_full", `At most ${MAX_OWNED} online Mortys.`);
  const t = now();
  const ids: string[] = [];
  const stmts = b.mortys.map((m: any) => {
    const id = randomId();
    ids.push(id);
    const data = JSON.stringify(m.data ?? {});
    if (data.length > 4000) throw new ApiError(400, "bad_field", "Morty data too large.");
    return ctx.env.DB.prepare(
      "INSERT INTO owned_mortys (id, user_id, morty_id, level, xp, data, created_at) VALUES (?, ?, ?, ?, ?, ?, ?)"
    ).bind(id, u.id, str(m.mortyId, "mortyId"), int(m.level, "level", 1, 100), int(m.xp ?? 0, "xp"), data, t);
  });
  await ctx.env.DB.batch(stmts);
  return ok({ ids });
}

export async function lockMorty(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ id?: unknown; locked?: unknown }>(ctx);
  const r = await ctx.env.DB.prepare("UPDATE owned_mortys SET locked = ? WHERE id = ? AND user_id = ?")
    .bind(b.locked ? 1 : 0, str(b.id, "id"), u.id).run();
  if (!r.meta.changes) throw new ApiError(404, "not_found", "No such Morty.");
  return ok();
}

// Body: { id, level, xp?, data? } - refreshes an uploaded Morty after it changed in the campaign.
// Mortys locked in a trade offer can't change, so the buyer gets what was listed.
export async function updateMorty(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ id?: unknown; level?: unknown; xp?: unknown; data?: unknown }>(ctx);
  const data = JSON.stringify(b.data ?? {});
  if (data.length > 4000) throw new ApiError(400, "bad_field", "Morty data too large.");
  const r = await ctx.env.DB.prepare("UPDATE owned_mortys SET level = ?, xp = ?, data = ? WHERE id = ? AND user_id = ? AND locked = 0")
    .bind(int(b.level, "level", 1, 100), int(b.xp ?? 0, "xp"), data, str(b.id, "id"), u.id).run();
  if (!r.meta.changes) throw new ApiError(404, "not_found", "No such unlocked Morty.");
  return ok();
}

// Body: { slot, mortyIds: [owned ids, max 5], active?: bool }
export async function editDeck(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ slot?: unknown; mortyIds?: unknown; active?: unknown }>(ctx);
  const slot = int(b.slot, "slot", 0, MAX_DECK_SLOTS - 1);
  if (!Array.isArray(b.mortyIds) || b.mortyIds.length > MAX_DECK || new Set(b.mortyIds).size !== b.mortyIds.length)
    throw new ApiError(400, "bad_field", `mortyIds must be up to ${MAX_DECK} different owned Morty ids.`);
  const ids = b.mortyIds.map((x) => str(x, "mortyIds[]"));
  if (ids.length) {
    const owned = await ctx.env.DB.prepare(
      `SELECT COUNT(*) AS n FROM owned_mortys WHERE user_id = ? AND id IN (${ids.map(() => "?").join(",")})`
    ).bind(u.id, ...ids).first<{ n: number }>();
    if (owned?.n !== ids.length) throw new ApiError(400, "not_owned", "Every deck Morty must be one of yours.");
  }
  const stmts = [];
  if (b.active) stmts.push(ctx.env.DB.prepare("UPDATE decks SET is_active = 0 WHERE user_id = ?").bind(u.id));
  stmts.push(
    ctx.env.DB.prepare(
      `INSERT INTO decks (user_id, slot, morty_ids, is_active) VALUES (?, ?, ?, ?)
       ON CONFLICT(user_id, slot) DO UPDATE SET morty_ids = excluded.morty_ids,
         is_active = CASE WHEN ? THEN 1 ELSE decks.is_active END`
    ).bind(u.id, slot, JSON.stringify(ids), b.active ? 1 : 0, b.active ? 1 : 0)
  );
  await ctx.env.DB.batch(stmts);
  return ok();
}

export async function setAvatar(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ avatarId?: unknown }>(ctx);
  await ctx.env.DB.prepare("UPDATE users SET avatar_id = ? WHERE id = ?").bind(str(b.avatarId, "avatarId"), u.id).run();
  return ok();
}
