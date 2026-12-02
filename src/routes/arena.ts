// /arena/* - ranked PvP. The server hands out a match (a real player's active deck, or a bot deck when nobody
// fits), the client plays it against that team, and reports the result once. Rating is Elo.
import { ApiError, Ctx, Env, User, body, json, now, ok, randomId, requireUser, setting, str } from "../lib.js";

const BOT_MORTYS = ["MortyDefault", "MortyMcPicklemorty", "MortyCopper", "MortyGolden", "MortyHammerhead", "MortyRaisedByWolves"];

// Energy regenerates one point per ARENA_ENERGY_REGEN_MINUTES up to ARENA_ENERGY_MAX.
export function currentEnergy(env: Env, u: User, t = now()): { energy: number; updated: number; nextIn: number } {
  const max = setting(env, "ARENA_ENERGY_MAX");
  const step = setting(env, "ARENA_ENERGY_REGEN_MINUTES") * 60;
  if (u.arena_energy >= max) return { energy: max, updated: t, nextIn: 0 };
  const gained = Math.floor((t - u.energy_updated) / step);
  const energy = Math.min(max, u.arena_energy + gained);
  const updated = energy >= max ? t : u.energy_updated + gained * step;
  return { energy, updated, nextIn: energy >= max ? 0 : step - ((t - updated) % step) };
}

export async function energy(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const e = currentEnergy(ctx.env, u);
  return ok({ energy: e.energy, max: setting(ctx.env, "ARENA_ENERGY_MAX"), nextPointInSeconds: e.nextIn });
}

export async function eventsList(ctx: Ctx): Promise<Response> {
  const t = now();
  const rows = await ctx.env.DB.prepare(
    "SELECT id, name, starts_at, ends_at, rules FROM tournaments WHERE ends_at > ? ORDER BY starts_at LIMIT 20"
  ).bind(t).all();
  return ok({
    serverTime: t,
    events: rows.results.map((r: any) => ({ id: r.id, name: r.name, startsAt: r.starts_at, endsAt: r.ends_at, rules: JSON.parse(r.rules) })),
  });
}

async function deckSnapshot(env: Env, userId: string) {
  const deck = await env.DB.prepare("SELECT morty_ids FROM decks WHERE user_id = ? AND is_active = 1").bind(userId).first<{ morty_ids: string }>();
  const ids: string[] = deck ? JSON.parse(deck.morty_ids) : [];
  if (!ids.length) return [];
  const rows = await env.DB.prepare(
    `SELECT morty_id, level, data FROM owned_mortys WHERE user_id = ? AND id IN (${ids.map(() => "?").join(",")})`
  ).bind(userId, ...ids).all();
  return rows.results.map((m: any) => ({ mortyId: m.morty_id, level: m.level, data: JSON.parse(m.data) }));
}

function botDeck(rating: number) {
  // Bots scale with rating: level 5 at 1000, +1 level per 25 rating, capped 5..100.
  const level = Math.max(5, Math.min(100, Math.round(5 + (rating - 1000) / 25)));
  const picks = [...BOT_MORTYS].sort(() => Math.random() - 0.5).slice(0, 3);
  return picks.map((mortyId) => ({ mortyId, level, data: {} }));
}

// POST /arena/battle/bot (original name) and /arena/battle/find: spends one energy and returns a match.
export async function findMatch(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const t = now();
  const e = currentEnergy(ctx.env, u, t);
  if (e.energy < 1) throw new ApiError(429, "no_energy", "No arena energy left.");
  const mine = await deckSnapshot(ctx.env, u.id);
  if (!mine.length) throw new ApiError(409, "empty_deck", "Set an active deck first (/session/deck/edit).");

  let opponent: { id: string; username: string; avatar_id: string; rating: number } | null = null;
  let deck: unknown[] = [];
  for (const window of [100, 250, 600]) {
    const cand = await ctx.env.DB.prepare(
      `SELECT u.id, u.username, u.avatar_id, u.rating FROM users u
       JOIN decks d ON d.user_id = u.id AND d.is_active = 1 AND d.morty_ids != '[]'
       WHERE u.id != ? AND u.rating BETWEEN ? AND ? ORDER BY RANDOM() LIMIT 1`
    ).bind(u.id, u.rating - window, u.rating + window).first<any>();
    if (cand) {
      deck = await deckSnapshot(ctx.env, cand.id);
      if (deck.length) { opponent = cand; break; }
    }
  }
  const isBot = !opponent;
  if (isBot) deck = botDeck(u.rating);
  const matchId = randomId();
  await ctx.env.DB.batch([
    ctx.env.DB.prepare("UPDATE users SET arena_energy = ?, energy_updated = ? WHERE id = ?").bind(e.energy - 1, e.updated, u.id),
    ctx.env.DB.prepare(
      "INSERT INTO arena_matches (id, user_id, opponent_id, opponent_deck, is_bot, created_at) VALUES (?, ?, ?, ?, ?, ?)"
    ).bind(matchId, u.id, opponent?.id ?? null, JSON.stringify(deck), isBot ? 1 : 0, t),
  ]);
  return ok({
    matchId,
    isBot,
    opponent: opponent
      ? { id: opponent.id, username: opponent.username, avatarId: opponent.avatar_id, rating: opponent.rating }
      : { id: null, username: "Arena Bot", avatarId: "PlayerAvatarRick", rating: u.rating },
    opponentDeck: deck,
    energyLeft: e.energy - 1,
  });
}

function eloDelta(mine: number, theirs: number, won: boolean, k: number): number {
  const expected = 1 / (1 + Math.pow(10, (theirs - mine) / 400));
  return Math.round(k * ((won ? 1 : 0) - expected));
}

// POST /arena/battle/report { matchId, result: "win" | "loss" } - once per match, within 30 minutes.
export async function report(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ matchId?: unknown; result?: unknown }>(ctx);
  const matchId = str(b.matchId, "matchId");
  if (b.result !== "win" && b.result !== "loss") throw new ApiError(400, "bad_field", "result must be win or loss.");
  const won = b.result === "win";
  const m = await ctx.env.DB.prepare("SELECT * FROM arena_matches WHERE id = ? AND user_id = ?").bind(matchId, u.id).first<any>();
  if (!m) throw new ApiError(404, "not_found", "No such match.");
  if (m.result) throw new ApiError(409, "already_reported", "This match was already reported.");
  const t = now();
  if (t - m.created_at > 30 * 60) throw new ApiError(410, "expired", "Match expired.");

  let oppRating = u.rating;
  if (m.opponent_id) {
    const o = await ctx.env.DB.prepare("SELECT rating FROM users WHERE id = ?").bind(m.opponent_id).first<{ rating: number }>();
    oppRating = o?.rating ?? u.rating;
  }
  const delta = eloDelta(u.rating, oppRating, won, m.is_bot ? 16 : 32);
  const stmts = [
    ctx.env.DB.prepare("UPDATE arena_matches SET result = ?, rating_delta = ?, reported_at = ? WHERE id = ? AND result IS NULL")
      .bind(b.result, delta, t, matchId),
    ctx.env.DB.prepare(`UPDATE users SET rating = MAX(0, rating + ?), wins = wins + ?, losses = losses + ? WHERE id = ?`)
      .bind(delta, won ? 1 : 0, won ? 0 : 1, u.id),
    // Tournament ladders running now count arena results: +3 a win, +1 a loss (for taking part).
    ctx.env.DB.prepare(
      `INSERT INTO tournament_entries (tournament_id, user_id, score, wins, losses)
       SELECT id, ?, ?, ?, ? FROM tournaments WHERE starts_at <= ? AND ends_at > ?
       ON CONFLICT(tournament_id, user_id) DO UPDATE SET score = score + excluded.score,
         wins = wins + excluded.wins, losses = losses + excluded.losses`
    ).bind(u.id, won ? 3 : 1, won ? 1 : 0, won ? 0 : 1, t, t),
  ];
  if (won) {
    stmts.push(
      ctx.env.DB.prepare(
        "INSERT INTO arena_rewards (id, user_id, kind, amount, reason, created_at) VALUES (?, ?, 'coins', ?, 'arena_win', ?)"
      ).bind(randomId(), u.id, m.is_bot ? 25 : 50, t)
    );
  }
  await ctx.env.DB.batch(stmts);
  return ok({ ratingDelta: delta, rating: Math.max(0, u.rating + delta) });
}

// GET /arena/scores/list?limit=50 - top ratings plus the caller's rank.
export async function scores(ctx: Ctx): Promise<Response> {
  const limit = Math.min(100, Math.max(1, parseInt(ctx.url.searchParams.get("limit") ?? "50", 10) || 50));
  const rows = await ctx.env.DB.prepare(
    "SELECT username, avatar_id, rating, wins, losses FROM users ORDER BY rating DESC, wins DESC LIMIT ?"
  ).bind(limit).all();
  let me = null;
  if (ctx.user) {
    const r = await ctx.env.DB.prepare("SELECT COUNT(*) + 1 AS rank FROM users WHERE rating > ?").bind(ctx.user.rating).first<{ rank: number }>();
    me = { rank: r?.rank ?? null, rating: ctx.user.rating };
  }
  return ok({
    entries: rows.results.map((r: any, i: number) => ({ rank: i + 1, username: r.username, avatarId: r.avatar_id, rating: r.rating, wins: r.wins, losses: r.losses })),
    me,
  });
}

export async function pendingRewards(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const rows = await ctx.env.DB.prepare(
    "SELECT id, kind, item_id, amount, reason, created_at FROM arena_rewards WHERE user_id = ? AND claimed_at IS NULL ORDER BY created_at"
  ).bind(u.id).all();
  return ok({ rewards: rows.results });
}

export async function rewardsList(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const rows = await ctx.env.DB.prepare(
    "SELECT id, kind, item_id, amount, reason, created_at, claimed_at FROM arena_rewards WHERE user_id = ? ORDER BY created_at DESC LIMIT 50"
  ).bind(u.id).all();
  return ok({ rewards: rows.results });
}

// POST /arena/rewards/claim { ids?: [...] } - claims the given (or all) pending coin/coupon rewards.
export async function claimRewards(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ ids?: unknown }>(ctx);
  const ids = Array.isArray(b.ids) ? b.ids.map((x) => str(x, "ids[]")) : null;
  const where = ids && ids.length ? `AND id IN (${ids.map(() => "?").join(",")})` : "";
  const rows = await ctx.env.DB.prepare(
    `SELECT id, kind, item_id, amount FROM arena_rewards WHERE user_id = ? AND claimed_at IS NULL ${where}`
  ).bind(u.id, ...(ids ?? [])).all<any>();
  let coins = 0, coupons = 0;
  const items: { itemId: string; amount: number }[] = [];
  for (const r of rows.results) {
    if (r.kind === "coins") coins += r.amount;
    else if (r.kind === "coupons") coupons += r.amount;
    else if (r.kind === "item") items.push({ itemId: r.item_id, amount: r.amount });
  }
  if (!rows.results.length) return ok({ coins: 0, coupons: 0, items: [] });
  const t = now();
  await ctx.env.DB.batch([
    ctx.env.DB.prepare(
      `UPDATE arena_rewards SET claimed_at = ? WHERE user_id = ? AND id IN (${rows.results.map(() => "?").join(",")}) AND claimed_at IS NULL`
    ).bind(t, u.id, ...rows.results.map((r: any) => r.id)),
    ctx.env.DB.prepare("UPDATE users SET coins = coins + ?, coupons = coupons + ? WHERE id = ?").bind(coins, coupons, u.id),
  ]);
  return ok({ coins, coupons, items });
}

export async function history(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const rows = await ctx.env.DB.prepare(
    `SELECT m.id, m.is_bot, m.result, m.rating_delta, m.created_at, o.username AS opponent
     FROM arena_matches m LEFT JOIN users o ON o.id = m.opponent_id
     WHERE m.user_id = ? ORDER BY m.created_at DESC LIMIT 30`
  ).bind(u.id).all();
  return ok({ matches: rows.results });
}

export const _test = { eloDelta, botDeck, json };
