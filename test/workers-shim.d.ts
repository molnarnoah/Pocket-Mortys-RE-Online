// Minimal Cloudflare Workers typings for offline type-checking (the real build uses @cloudflare/workers-types).
interface D1Result<T = unknown> { results: T[]; success: boolean; meta: { changes: number; [k: string]: unknown } }
interface D1PreparedStatement {
  bind(...values: unknown[]): D1PreparedStatement;
  first<T = Record<string, unknown>>(col?: string): Promise<T | null>;
  all<T = Record<string, unknown>>(): Promise<D1Result<T>>;
  run<T = Record<string, unknown>>(): Promise<D1Result<T>>;
}
interface D1Database {
  prepare(query: string): D1PreparedStatement;
  batch<T = unknown>(statements: D1PreparedStatement[]): Promise<D1Result<T>[]>;
}
interface ExportedHandler<Env = unknown> { fetch?(request: Request, env: Env, ctx?: unknown): Response | Promise<Response> }
