import type { D1Like } from "./worker.ts";

export const REFERRAL_DISCOUNT_PERCENT = 15;
export const REFERRAL_COMMISSION_PERCENT = 20;
export const REFERRAL_TRIAL_EXPORTS = 5;
export const REFERRAL_HOLD_SECONDS = 7 * 86400;
export const REFERRAL_BONUS_CAP = 25;

export interface ReferralCodeRow {
  code: string;
  owner_user_id: string | null;
  owner_email: string;
  owner_name: string;
  discount_percent: number;
  commission_percent: number;
  status: string;
  is_vanity: number;
  note: string;
}

export interface ReferralAttributionRow {
  id: string;
  product: string;
  subject_key: string;
  referral_code: string;
  credits_granted: number;
  credits_used: number;
  referrer_rewarded: number;
}

export function normalizeReferralCode(raw: string): string {
  const clean = String(raw || "")
    .trim()
    .toUpperCase()
    .replace(/\s+/g, "");
  if (!clean) return "";
  const m = clean.match(/^GA-?(\d{6})$/);
  return m ? `GA-${m[1]}` : "";
}

export function discountedAmountVnd(originalVnd: number, discountPercent = REFERRAL_DISCOUNT_PERCENT): number {
  if (!Number.isFinite(originalVnd) || originalVnd <= 0) return 0;
  const pct = Math.max(0, Math.min(50, Math.round(Number(discountPercent) || 0)));
  if (pct === 0) return Math.round(originalVnd);
  return Math.max(1000, Math.round((originalVnd * (100 - pct)) / 100 / 1000) * 1000);
}

export function commissionAmountVnd(paidVnd: number, commissionPercent = REFERRAL_COMMISSION_PERCENT): number {
  if (!Number.isFinite(paidVnd) || paidVnd <= 0) return 0;
  const pct = Math.max(0, Math.min(50, Math.round(Number(commissionPercent) || 0)));
  return Math.max(0, Math.round((paidVnd * pct) / 100));
}

function nowSec(): number {
  return Math.floor(Date.now() / 1000);
}

const ensuredOrdersDbs = new WeakSet<object>();

export async function ensureReferralTables(db: D1Like): Promise<void> {
  const ts = nowSec();
  await db
    .prepare(
      `CREATE TABLE IF NOT EXISTS referral_codes (
        code TEXT PRIMARY KEY,
        owner_user_id TEXT UNIQUE,
        owner_email TEXT NOT NULL DEFAULT '',
        owner_name TEXT NOT NULL DEFAULT '',
        discount_percent INTEGER NOT NULL DEFAULT 15,
        commission_percent INTEGER NOT NULL DEFAULT 20,
        status TEXT NOT NULL DEFAULT 'active',
        is_vanity INTEGER NOT NULL DEFAULT 0,
        note TEXT NOT NULL DEFAULT '',
        bank_bin TEXT NOT NULL DEFAULT '',
        bank_name TEXT NOT NULL DEFAULT '',
        bank_account_no TEXT NOT NULL DEFAULT '',
        bank_account_name TEXT NOT NULL DEFAULT '',
        terms_accepted_at INTEGER,
        created_at INTEGER NOT NULL,
        updated_at INTEGER NOT NULL
      )`
    )
    .run();

  await db
    .prepare(
      `INSERT OR IGNORE INTO referral_codes
        (code, owner_user_id, owner_email, owner_name, discount_percent, commission_percent, status, is_vanity, note, created_at, updated_at)
       VALUES ('GA-888888', NULL, '', 'Phúc Trần · Câu Chuyện Kiến Trúc', 15, 20, 'active', 1, 'Mã số đẹp đầu tiên · Kênh TikTok Câu Chuyện Kiến Trúc', ?, ?)`
    )
    .bind(ts, ts)
    .run();

  await db
    .prepare(
      `CREATE TABLE IF NOT EXISTS referral_attributions (
        id TEXT PRIMARY KEY,
        product TEXT NOT NULL,
        subject_key TEXT NOT NULL,
        subject_email TEXT NOT NULL DEFAULT '',
        referral_code TEXT NOT NULL,
        credits_granted INTEGER NOT NULL DEFAULT 5,
        credits_used INTEGER NOT NULL DEFAULT 0,
        referrer_rewarded INTEGER NOT NULL DEFAULT 0,
        created_at INTEGER NOT NULL,
        updated_at INTEGER NOT NULL,
        UNIQUE(product, subject_key)
      )`
    )
    .run();

  await db
    .prepare(
      `CREATE TABLE IF NOT EXISTS referral_bonus_credits (
        subject_key TEXT PRIMARY KEY,
        credits_earned INTEGER NOT NULL DEFAULT 0,
        credits_used INTEGER NOT NULL DEFAULT 0,
        updated_at INTEGER NOT NULL
      )`
    )
    .run();

  await db
    .prepare(
      `CREATE TABLE IF NOT EXISTS referral_conversions (
        id TEXT PRIMARY KEY,
        product TEXT NOT NULL,
        order_id TEXT NOT NULL UNIQUE,
        order_code TEXT NOT NULL,
        plan_id TEXT NOT NULL,
        referral_code TEXT NOT NULL,
        buyer_user_id TEXT NOT NULL DEFAULT '',
        buyer_email TEXT NOT NULL DEFAULT '',
        buyer_machine_hash TEXT NOT NULL DEFAULT '',
        original_amount_vnd INTEGER NOT NULL,
        discount_percent INTEGER NOT NULL DEFAULT 15,
        discount_vnd INTEGER NOT NULL,
        paid_amount_vnd INTEGER NOT NULL,
        commission_percent INTEGER NOT NULL DEFAULT 20,
        commission_vnd INTEGER NOT NULL,
        status TEXT NOT NULL DEFAULT 'pending_order',
        paid_at INTEGER,
        available_at INTEGER,
        created_at INTEGER NOT NULL
      )`
    )
    .run();

  if (!ensuredOrdersDbs.has(db as unknown as object)) {
    const orderCols = [
      "ALTER TABLE orders ADD COLUMN referral_code TEXT NOT NULL DEFAULT ''",
      "ALTER TABLE orders ADD COLUMN original_amount_vnd INTEGER NOT NULL DEFAULT 0",
      "ALTER TABLE orders ADD COLUMN discount_vnd INTEGER NOT NULL DEFAULT 0",
    ];
    for (const sql of orderCols) {
      try {
        await db.prepare(sql).run();
      } catch {
        // Column already exists or table is not present in isolated schema
      }
    }
    ensuredOrdersDbs.add(db as unknown as object);
  }
}

export async function validateReferralCode(
  db: D1Like,
  rawCode: string,
  opts: { buyerEmail?: string; machineHash?: string } = {}
): Promise<{
  valid: boolean;
  code: string;
  discount_percent: number;
  commission_percent: number;
  owner_label: string;
  already_claimed: boolean;
  message: string;
}> {
  const code = normalizeReferralCode(rawCode);
  if (!code) {
    return {
      valid: false,
      code: "",
      discount_percent: 0,
      commission_percent: 0,
      owner_label: "",
      already_claimed: false,
      message: "Mã giới thiệu có dạng GA-XXXXXX (6 chữ số, ví dụ GA-888888).",
    };
  }

  await ensureReferralTables(db);
  const row = await db
    .prepare("SELECT * FROM referral_codes WHERE code = ?")
    .bind(code)
    .first<ReferralCodeRow>();

  if (!row || row.status !== "active") {
    return {
      valid: false,
      code,
      discount_percent: 0,
      commission_percent: 0,
      owner_label: "",
      already_claimed: false,
      message: "Mã giới thiệu không tồn tại hoặc đang tạm ngưng.",
    };
  }

  const buyerEmail = (opts.buyerEmail || "").trim().toLowerCase();
  if (buyerEmail && row.owner_email && buyerEmail === row.owner_email.trim().toLowerCase()) {
    return {
      valid: false,
      code,
      discount_percent: 0,
      commission_percent: 0,
      owner_label: "",
      already_claimed: false,
      message: "Bạn không thể tự áp mã giới thiệu của chính mình.",
    };
  }

  let alreadyClaimed = false;
  const mh = (opts.machineHash || "").trim().toLowerCase();
  if (/^[a-f0-9]{64}$/i.test(mh)) {
    const attr = await db
      .prepare("SELECT id FROM referral_attributions WHERE product = 'desktop' AND subject_key = ?")
      .bind(`desktop:${mh}`)
      .first();
    alreadyClaimed = Boolean(attr);
  }

  const discountPct = Number(row.discount_percent || REFERRAL_DISCOUNT_PERCENT);
  const commissionPct = Number(row.commission_percent || REFERRAL_COMMISSION_PERCENT);
  return {
    valid: true,
    code: row.code,
    discount_percent: discountPct,
    commission_percent: commissionPct,
    owner_label: row.owner_name || row.code,
    already_claimed: alreadyClaimed,
    message: `Áp mã ${row.code} thành công — giảm ${discountPct}% trực tiếp khi thanh toán.`,
  };
}

export async function getMachineExportCredits(
  db: D1Like,
  machineHash: string
): Promise<{
  claimed: boolean;
  referral_code: string;
  granted: number;
  used: number;
  remaining: number;
}> {
  const mh = (machineHash || "").trim().toLowerCase();
  if (!/^[a-f0-9]{64}$/i.test(mh)) {
    return { claimed: false, referral_code: "", granted: 0, used: 0, remaining: 0 };
  }
  try {
    await ensureReferralTables(db);
    const key = `desktop:${mh}`;
    const attr = await db
      .prepare("SELECT * FROM referral_attributions WHERE product = 'desktop' AND subject_key = ?")
      .bind(key)
      .first<ReferralAttributionRow>();
    const bonus = await db
      .prepare("SELECT credits_earned, credits_used FROM referral_bonus_credits WHERE subject_key = ?")
      .bind(key)
      .first<{ credits_earned: number; credits_used: number }>();

    const g1 = Number(attr?.credits_granted || 0);
    const u1 = Number(attr?.credits_used || 0);
    const g2 = Number(bonus?.credits_earned || 0);
    const u2 = Number(bonus?.credits_used || 0);
    const granted = g1 + g2;
    const used = u1 + u2;
    return {
      claimed: Boolean(attr),
      referral_code: attr?.referral_code || "",
      granted,
      used,
      remaining: Math.max(0, granted - used),
    };
  } catch {
    return { claimed: false, referral_code: "", granted: 0, used: 0, remaining: 0 };
  }
}

export async function claimDesktopReferral(
  db: D1Like,
  rawCode: string,
  machineHash: string
): Promise<{
  ok: boolean;
  status: number;
  error?: string;
  message: string;
  code?: string;
  remaining?: number;
  granted?: number;
}> {
  const mh = (machineHash || "").trim().toLowerCase();
  if (!/^[a-f0-9]{64}$/i.test(mh)) {
    return { ok: false, status: 400, error: "INVALID_MACHINE_HASH", message: "Mã định danh máy không hợp lệ." };
  }

  const check = await validateReferralCode(db, rawCode, { machineHash: mh });
  if (!check.valid) {
    return { ok: false, status: 400, error: "INVALID_REFERRAL_CODE", message: check.message };
  }
  if (check.already_claimed) {
    const cur = await getMachineExportCredits(db, mh);
    return {
      ok: false,
      status: 409,
      error: "ALREADY_CLAIMED",
      message: `Máy này đã nhận ưu đãi giới thiệu (${cur.referral_code}) trước đó. Hiện còn ${cur.remaining}/${cur.granted} lượt xuất miễn phí.`,
      code: cur.referral_code,
      remaining: cur.remaining,
      granted: cur.granted,
    };
  }

  const ts = nowSec();
  const key = `desktop:${mh}`;
  const res = await db
    .prepare(
      `INSERT OR IGNORE INTO referral_attributions
        (id, product, subject_key, subject_email, referral_code, credits_granted, credits_used, referrer_rewarded, created_at, updated_at)
       VALUES (?, 'desktop', ?, '', ?, ?, 0, 0, ?, ?)`
    )
    .bind(crypto.randomUUID(), key, check.code, REFERRAL_TRIAL_EXPORTS, ts, ts)
    .run();

  if ((res.meta?.changes ?? 0) === 0) {
    const cur = await getMachineExportCredits(db, mh);
    return {
      ok: false,
      status: 409,
      error: "ALREADY_CLAIMED",
      message: `Máy này đã kích hoạt mã giới thiệu trước đó (còn ${cur.remaining} lượt xuất).`,
      code: cur.referral_code,
      remaining: cur.remaining,
      granted: cur.granted,
    };
  }

  return {
    ok: true,
    status: 200,
    code: check.code,
    granted: REFERRAL_TRIAL_EXPORTS,
    remaining: REFERRAL_TRIAL_EXPORTS,
    message: `Đã kích hoạt mã ${check.code}: tặng ngay ${REFERRAL_TRIAL_EXPORTS} lượt xuất file Pro miễn phí & giảm ${check.discount_percent}% khi mua bản quyền!`,
  };
}

export async function consumeDesktopExportCredit(
  db: D1Like,
  machineHash: string
): Promise<{
  ok: boolean;
  remaining: number;
  granted: number;
  used: number;
  referral_code: string;
  message: string;
}> {
  const mh = (machineHash || "").trim().toLowerCase();
  if (!/^[a-f0-9]{64}$/i.test(mh)) {
    return { ok: false, remaining: 0, granted: 0, used: 0, referral_code: "", message: "Mã máy không hợp lệ." };
  }

  await ensureReferralTables(db);
  const ts = nowSec();
  const key = `desktop:${mh}`;

  const upd = await db
    .prepare(
      `UPDATE referral_attributions
       SET credits_used = credits_used + 1, updated_at = ?
       WHERE product = 'desktop' AND subject_key = ? AND credits_used < credits_granted`
    )
    .bind(ts, key)
    .run();

  let consumed = (upd.meta?.changes ?? 0) > 0;
  if (!consumed) {
    const updBonus = await db
      .prepare(
        `UPDATE referral_bonus_credits
         SET credits_used = credits_used + 1, updated_at = ?
         WHERE subject_key = ? AND credits_used < credits_earned`
      )
      .bind(ts, key)
      .run();
    consumed = (updBonus.meta?.changes ?? 0) > 0;
  }

  const cur = await getMachineExportCredits(db, mh);
  if (!consumed) {
    return {
      ok: false,
      remaining: cur.remaining,
      granted: cur.granted,
      used: cur.used,
      referral_code: cur.referral_code,
      message: cur.claimed
        ? "Bạn đã dùng hết 5 lượt xuất Pro miễn phí. Nhập mã giới thiệu để giảm 15% khi mua bản quyền trọn đời."
        : "Nhập mã giới thiệu (ví dụ GA-888888) trong mục Bản quyền để nhận ngay 5 lượt xuất Pro miễn phí.",
    };
  }

  // Reward the referrer's Web account once on the referred machine's first real export (capped at 25 bonus credits)
  try {
    const attr = await db
      .prepare(
        "SELECT id, referral_code, referrer_rewarded FROM referral_attributions WHERE product = 'desktop' AND subject_key = ?"
      )
      .bind(key)
      .first<ReferralAttributionRow>();
    if (attr && Number(attr.referrer_rewarded) === 0) {
      const mark = await db
        .prepare("UPDATE referral_attributions SET referrer_rewarded = 1, updated_at = ? WHERE id = ? AND referrer_rewarded = 0")
        .bind(ts, attr.id)
        .run();
      if ((mark.meta?.changes ?? 0) > 0) {
        const refCode = await db
          .prepare("SELECT owner_user_id FROM referral_codes WHERE code = ? AND status = 'active'")
          .bind(attr.referral_code)
          .first<{ owner_user_id: string | null }>();
        if (refCode?.owner_user_id) {
          const refKey = `web:${refCode.owner_user_id}`;
          await db
            .prepare(
              `INSERT INTO referral_bonus_credits (subject_key, credits_earned, credits_used, updated_at)
               VALUES (?, ?, 0, ?)
               ON CONFLICT(subject_key) DO UPDATE SET
                 credits_earned = MIN(?, credits_earned + ?),
                 updated_at = excluded.updated_at`
            )
            .bind(refKey, REFERRAL_TRIAL_EXPORTS, ts, REFERRAL_BONUS_CAP, REFERRAL_TRIAL_EXPORTS)
            .run();
        }
      }
    }
  } catch {
    // Non-fatal: never block user's export if referrer bonus update skips
  }

  return {
    ok: true,
    remaining: cur.remaining,
    granted: cur.granted,
    used: cur.used,
    referral_code: cur.referral_code,
    message: `Đã dùng 1 lượt xuất Pro miễn phí (còn ${cur.remaining}/${cur.granted} lượt).`,
  };
}

export async function recordDesktopPendingConversion(
  db: D1Like,
  params: {
    orderCode: string;
    seats: number;
    referralCode: string;
    buyerEmail: string;
    machineHash: string;
    originalAmountVnd: number;
    discountPercent: number;
    paidAmountVnd: number;
    commissionPercent: number;
  }
): Promise<void> {
  await ensureReferralTables(db);
  const ts = nowSec();
  const discountVnd = Math.max(0, params.originalAmountVnd - params.paidAmountVnd);
  const commissionVnd = commissionAmountVnd(params.paidAmountVnd, params.commissionPercent);
  await db
    .prepare(
      `INSERT OR REPLACE INTO referral_conversions
        (id, product, order_id, order_code, plan_id, referral_code, buyer_user_id, buyer_email, buyer_machine_hash,
         original_amount_vnd, discount_percent, discount_vnd, paid_amount_vnd, commission_percent, commission_vnd,
         status, paid_at, available_at, created_at)
       VALUES (?, 'desktop', ?, ?, ?, ?, '', ?, ?, ?, ?, ?, ?, ?, ?, 'pending_order', NULL, NULL, ?)`
    )
    .bind(
      crypto.randomUUID(),
      params.orderCode,
      params.orderCode,
      `desktop_${params.seats}_seat${params.seats > 1 ? "s" : ""}`,
      params.referralCode,
      params.buyerEmail.toLowerCase(),
      params.machineHash.toLowerCase(),
      params.originalAmountVnd,
      params.discountPercent,
      discountVnd,
      params.paidAmountVnd,
      params.commissionPercent,
      commissionVnd,
      ts
    )
    .run();
}

export async function confirmDesktopPaidConversion(db: D1Like, orderCode: string, paidAtSec: number): Promise<void> {
  try {
    await ensureReferralTables(db);
    await db
      .prepare(
        `UPDATE referral_conversions
         SET status = 'pending_hold', paid_at = ?, available_at = ?
         WHERE product = 'desktop' AND order_id = ? AND status = 'pending_order'`
      )
      .bind(paidAtSec, paidAtSec + REFERRAL_HOLD_SECONDS, orderCode)
      .run();
  } catch {
    // Non-fatal: order fulfillment must never fail because of analytics ledger
  }
}
