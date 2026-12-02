// Raid bosses: one shared boss per event; every player's attack damage comes off the same HP pool.
// /raid/current, /raid/attack, /raid/rewards/claim, and /shard/scores (the original client's raid leaderboard path).
import { ApiError, Ctx, body, int, now, ok, randomId, requireUser, str } from "../lib.js";

const MAX_DAMAGE_PER_ATTACK = 5000;
const MAX_ATTACKS_PER_RAID = 20;

async function activeRaid(ctx: Ctx) {
  const t = now();
  return ctx.env.DB.prepare("SELECT * FROM raid_events WHERE starts_at <= ? AND ends_at > ? ORDER BY starts_at DESC LIMIT 1")
    .bind(t, t).first<any>();
}

function raidOut(r: any) {
  return { id: r.id, bossMortyId: r.boss_morty, bossLevel: r.boss_level, hp: r.hp, maxHp: r.max_hp, startsAt: r.starts_at, endsAt: r.ends_at, defeated: r.hp <= 0 };
}

export async function current(ctx: Ctx): Promise<Response> {
  const r = await activeRaid(ctx);
  if (!r) return ok({ raid: null, serverTime: now() });
  let me = null;
  if (ctx.user) {
    me = await ctx.env.DB.prepare("SELECT damage, attempts, claimed FROM raid_contributions WHERE raid_id = ? AND user_id = ?")
      .bind(r.id, ctx.user.id).first();
  }
  return ok({ raid: raidOut(r), me, serverTime: now() });
}

// POST /raid/attack { raidId, damage } - the client fights the boss locally and reports the damage dealt.
export async function attack(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ raidId?: unknown; damage?: unknown }>(ctx);
  const raidId = str(b.raidId, "raidId");
  const damage = int(b.damage, "damage", 0, MAX_DAMAGE_PER_ATTACK);
  const r = await activeRaid(ctx);
  if (!r || r.id !== raidId) throw new ApiError(404, "not_active", "That raid isn't running.");
  if (r.hp <= 0) throw new ApiError(409, "defeated", "The boss is already down.");
  const c = await ctx.env.DB.prepare("SELECT attempts FROM raid_contributions WHERE raid_id = ? AND user_id = ?").bind(raidId, u.id).first<any>();
  if ((c?.attempts ?? 0) >= MAX_ATTACKS_PER_RAID) throw new ApiError(429, "no_attempts", "No attacks left for this raid.");
  await ctx.env.DB.batch([
    ctx.env.DB.prepare("UPDATE raid_events SET hp = MAX(0, hp - ?) WHERE id = ?").bind(damage, raidId),
    ctx.env.DB.prepare(
      `INSERT INTO raid_contributions (raid_id, user_id, damage, attempts) VALUES (?, ?, ?, 1)
       ON CONFLICT(raid_id, user_id) DO UPDATE SET damage = damage + excluded.damage, attempts = attempts + 1`
    ).bind(raidId, u.id, damage),
  ]);
  const after = await ctx.env.DB.prepare("SELECT * FROM raid_events WHERE id = ?").bind(raidId).first<any>();
  return ok({ raid: raidOut(after) });
}

// GET /shard/scores?raidId= - damage leaderboard for a raid (defaults to the running one).
export async function scores(ctx: Ctx): Promise<Response> {
  const raidId = ctx.url.searchParams.get("raidId") ?? (await activeRaid(ctx))?.id;
  if (!raidId) return ok({ entries: [] });
  const rows = await ctx.env.DB.prepare(
    `SELECT u.username, u.avatar_id, c.damage, c.attempts FROM raid_contributions c JOIN users u ON u.id = c.user_id
     WHERE c.raid_id = ? ORDER BY c.damage DESC LIMIT 100`
  ).bind(raidId).all();
  return ok({ raidId, entries: rows.results.map((r: any, i: number) => ({ rank: i + 1, ...r })) });
}

// POST /raid/rewards/claim { raidId } - after a raid the boss was beaten in: coupons by share of damage.
export async function claim(ctx: Ctx): Promise<Response> {
  const u = requireUser(ctx);
  const b = await body<{ raidId?: unknown }>(ctx);
  const raidId = str(b.raidId, "raidId");
  const r = await ctx.env.DB.prepare("SELECT * FROM raid_events WHERE id = ?").bind(raidId).first<any>();
  if (!r) throw new ApiError(404, "not_found", "No such raid.");
  if (r.hp > 0 && r.ends_at > now()) throw new ApiError(409, "not_over", "The raid isn't over yet.");
  const c = await ctx.env.DB.prepare("SELECT damage, claimed FROM raid_contributions WHERE raid_id = ? AND user_id = ?").bind(raidId, u.id).first<any>();
  if (!c || c.damage <= 0) throw new ApiError(404, "no_contribution", "You didn't fight this boss.");
  if (c.claimed) throw new ApiError(409, "already_claimed", "Already claimed.");
  const won = r.hp <= 0;
  const coins = won ? 100 + Math.floor((c.damage / r.max_hp) * 1000) : 20;
  const coupons = won ? 1 : 0;
  const res = await ctx.env.DB.batch([
    ctx.env.DB.prepare("UPDATE raid_contributions SET claimed = 1 WHERE raid_id = ? AND user_id = ? AND claimed = 0").bind(raidId, u.id),
    ctx.env.DB.prepare(
      `UPDATE users SET coins = coins + ?, coupons = coupons + ? WHERE id = ?
       AND EXISTS (SELECT 1 FROM raid_contributions WHERE raid_id = ? AND user_id = ? AND claimed = 1)`
    ).bind(coins, coupons, u.id, raidId, u.id),
  ]);
  if (!res[0].meta.changes) throw new ApiError(409, "already_claimed", "Already claimed.");
  return ok({ coins, coupons, bossDefeated: won });
}

export function newRaid(bossMortyId: string, bossLevel: number, maxHp: number, startsAt: number, endsAt: number) {
  return { id: randomId(), bossMortyId, bossLevel, maxHp, startsAt, endsAt };
}
