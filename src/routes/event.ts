// Tournaments ("events" in the original client): timed ladders fed by arena results.
// /event/check, /event/brackets, /event/pendingRewards, /event/claimRewards, plus admin creation of events/raids.
import { ApiError, Ctx, body, int, now, ok, randomId, requireUser, str } from "../lib.js";

export async function check(ctx: Ctx): Promise<Response> {
  const t = now();
  const rows = await ctx.env.DB.prepare(
    "SELECT id, name, starts_at, ends_at, rules FROM tournaments WHERE starts_at <= ? AND ends_at > ? ORDER BY ends_at"
  ).bind(t, t).all();
  return ok({
    serverTime: t,
    active: rows.results.map((r: any) => ({ id: r.id, name: r.name, startsAt: r.starts_at, endsAt: r.ends_at, rules: JSON.parse(r.rules) })),
  });
}

// GET /event/brackets?eventId= - standings for an event (defaults to the one ending soonest).
export async function brackets(ctx: Ctx): Promise<Response> {
  const t = now();
  let id = ctx.url.searchParams.get("eventId");
  if (!id) {
    const r = await ctx.env.DB.prepare("SELECT id FROM tournaments WHERE starts_at <= ? AND ends_at > ? ORDER BY ends_at LIMIT 1")
      .bind(t, t).first<{ id: string }>();
    id = r?.id ?? null;
  }
  if (!id) return ok({ eventId: null, entries: [] });
  const rows = await ctx.env.DB.prepare(
    `SELECT u.username, u.avatar_id, e.score, e.wins, e.losses FROM tournament_entries e JOIN users u ON u.id = e.user_id
     WHERE e.tournament_id = ? ORDER BY e.score DESC, e.wins DESC LIMIT 100`
  ).bind(id).all();
  return ok({ eventId: id, entries: rows.results.map((r: any, i: number) => ({ rank: i + 1, ...r })) });
}

function rewardForRank(rank: number): { coins: number; coupons: number } {
  if (rank === 1) return { coins: 1000, coupons: 5 };
  if (rank <= 3) return { coins: 600, coupons: 3 };
  if (rank <= 10) return { coins: 300, coupons: 1 };
  return { coins: 100, coupons: 0 };
}

async function finishedUnclaimed(ctx: Ctx, userId: string) {
  const rows = await ctx.env.DB.prepare(
    `SELECT e.tournament_id, t.name, e.score,
       (SELECT COUNT(*) + 1 FROM tournament_entries x WHERE x.tournament_id = e.tournament_id AND x.score > e.score) AS rank
     FROM tournament_entries e JOIN tournaments t ON t.id = e.tournament_id
     WHERE e.user_id = ? AND e.claimed = 0 AND t.ends_at <= ?`
  ).bind(userId, now()).all<any>();
  return rows.results.map((r) => ({ eventId: r.tournament_id, name: r.name, score: r.score, rank: r.rank, ...rewardForRank(r.rank) }));
}

export async function pendingRewards(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  return ok({ rewards: await finishedUnclaimed(ctx, u.id) });
}

export async function claimRewards(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const list = await finishedUnclaimed(ctx, u.id);
  if (!list.length) return ok({ coins: 0, coupons: 0, events: [] });
  const stmts = [];
  let coins = 0, coupons = 0;
  for (const r of list) {
    coins += r.coins;
    coupons += r.coupons;
    stmts.push(ctx.env.DB.prepare("UPDATE tournament_entries SET claimed = 1 WHERE tournament_id = ? AND user_id = ?").bind(r.eventId, u.id));
  }
  stmts.push(ctx.env.DB.prepare("UPDATE users SET coins = coins + ?, coupons = coupons + ? WHERE id = ?").bind(coins, coupons, u.id));
  await ctx.env.DB.batch(stmts);
  return ok({ coins, coupons, events: list });
}

// ---- admin (needs the ADMIN_KEY secret in the X-Admin-Key header) ----

export function requireAdmin(ctx: Ctx) {
  const key = (ctx.env as any).ADMIN_KEY as string | undefined;
  if (!key || ctx.req.headers.get("x-admin-key") !== key) throw new ApiError(403, "forbidden", "Admin key required.");
}

// POST /admin/event/create { name, startsAt, endsAt, rules? }
export async function adminCreateEvent(ctx: Ctx): Promise<Response> {
  requireAdmin(ctx);
  const b = await body<any>(ctx);
  const id = randomId();
  const startsAt = int(b.startsAt, "startsAt");
  const endsAt = int(b.endsAt, "endsAt");
  if (endsAt <= startsAt) throw new ApiError(400, "bad_field", "endsAt must be after startsAt.");
  await ctx.env.DB.prepare("INSERT INTO tournaments (id, name, starts_at, ends_at, rules) VALUES (?, ?, ?, ?, ?)")
    .bind(id, str(b.name, "name", 1, 80), startsAt, endsAt, JSON.stringify(b.rules ?? {})).run();
  return ok({ id });
}

// POST /admin/raid/create { bossMortyId, bossLevel, maxHp, startsAt, endsAt }
export async function adminCreateRaid(ctx: Ctx): Promise<Response> {
  requireAdmin(ctx);
  const b = await body<any>(ctx);
  const id = randomId();
  const maxHp = int(b.maxHp, "maxHp", 1);
  const startsAt = int(b.startsAt, "startsAt");
  const endsAt = int(b.endsAt, "endsAt");
  if (endsAt <= startsAt) throw new ApiError(400, "bad_field", "endsAt must be after startsAt.");
  await ctx.env.DB.prepare(
    "INSERT INTO raid_events (id, boss_morty, boss_level, max_hp, hp, starts_at, ends_at) VALUES (?, ?, ?, ?, ?, ?, ?)"
  ).bind(id, str(b.bossMortyId, "bossMortyId"), int(b.bossLevel, "bossLevel", 1, 200), maxHp, maxHp, startsAt, endsAt).run();
  return ok({ id });
}
