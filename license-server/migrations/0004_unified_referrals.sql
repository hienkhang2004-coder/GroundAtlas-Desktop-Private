-- GroundAtlas Unified Referral & Single-Tier Affiliate Schema (Web + Native Desktop)
-- Shared Cloudflare D1 database: groundatlas-licenses (83064ffa-ff3a-471b-869b-ac71143e308b)
-- Rules:
--   * Strictly SINGLE-TIER direct referral (1 cấp trực tiếp — no MLM / no multi-level downlines)
--   * Uniform 15% checkout discount on Web (Plus/Pro) & Desktop (1/3/5/10 seats)
--   * Uniform 20% commission on actual net paid amount (7-day hold before available; min payout 100,000 VND)
--   * 5 free export credits per referred new account (Web) or physical machine_hash (Desktop)

-- 1. Extend Desktop orders table to record referral discount details
ALTER TABLE orders ADD COLUMN referral_code TEXT NOT NULL DEFAULT '';
ALTER TABLE orders ADD COLUMN original_amount_vnd INTEGER NOT NULL DEFAULT 0;
ALTER TABLE orders ADD COLUMN discount_vnd INTEGER NOT NULL DEFAULT 0;

-- 2. Master referral codes (format GA-XXXXXX, shared by Web & Desktop)
CREATE TABLE IF NOT EXISTS referral_codes (
  code TEXT PRIMARY KEY,
  owner_user_id TEXT UNIQUE,
  owner_email TEXT NOT NULL DEFAULT '',
  owner_name TEXT NOT NULL DEFAULT '',
  discount_percent INTEGER NOT NULL DEFAULT 15,
  commission_percent INTEGER NOT NULL DEFAULT 20,
  status TEXT NOT NULL DEFAULT 'active', -- active | paused | revoked
  is_vanity INTEGER NOT NULL DEFAULT 0,
  note TEXT NOT NULL DEFAULT '',
  bank_bin TEXT NOT NULL DEFAULT '',
  bank_name TEXT NOT NULL DEFAULT '',
  bank_account_no TEXT NOT NULL DEFAULT '',
  bank_account_name TEXT NOT NULL DEFAULT '',
  terms_accepted_at INTEGER,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_referral_codes_email ON referral_codes(owner_email);
CREATE INDEX IF NOT EXISTS idx_referral_codes_status ON referral_codes(status, created_at DESC);

-- Pre-seed vanity code #1 for Phúc Trần (Câu Chuyện Kiến Trúc)
INSERT OR IGNORE INTO referral_codes (
  code, owner_user_id, owner_email, owner_name,
  discount_percent, commission_percent, status, is_vanity, note,
  created_at, updated_at
) VALUES (
  'GA-888888', NULL, '', 'Phúc Trần · Câu Chuyện Kiến Trúc',
  15, 20, 'active', 1, 'Mã số đẹp đầu tiên · Kênh TikTok Câu Chuyện Kiến Trúc',
  CAST(strftime('%s', 'now') AS INTEGER), CAST(strftime('%s', 'now') AS INTEGER)
);

-- 3. Trial export-credit attributions (strictly 1x per Web user_id and 1x per Desktop hardware machine_hash)
CREATE TABLE IF NOT EXISTS referral_attributions (
  id TEXT PRIMARY KEY,
  product TEXT NOT NULL,                 -- web | desktop
  subject_key TEXT NOT NULL,             -- web:<user_id> | desktop:<machine_hash>
  subject_email TEXT NOT NULL DEFAULT '',
  referral_code TEXT NOT NULL,
  credits_granted INTEGER NOT NULL DEFAULT 5,
  credits_used INTEGER NOT NULL DEFAULT 0,
  referrer_rewarded INTEGER NOT NULL DEFAULT 0,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL,
  UNIQUE(product, subject_key)
);

CREATE INDEX IF NOT EXISTS idx_ref_attr_code ON referral_attributions(referral_code, created_at DESC);

-- 4. Referrer bonus export credits earned when referred users use their first real export (capped at 25)
CREATE TABLE IF NOT EXISTS referral_bonus_credits (
  subject_key TEXT PRIMARY KEY,          -- web:<user_id> | desktop:<machine_hash>
  credits_earned INTEGER NOT NULL DEFAULT 0,
  credits_used INTEGER NOT NULL DEFAULT 0,
  updated_at INTEGER NOT NULL
);

-- 5. Unified single-tier conversion ledger across BOTH Web and Desktop paid orders
CREATE TABLE IF NOT EXISTS referral_conversions (
  id TEXT PRIMARY KEY,
  product TEXT NOT NULL,                 -- web | desktop
  order_id TEXT NOT NULL UNIQUE,         -- Web ga_orders.id | Desktop order_code
  order_code TEXT NOT NULL,
  plan_id TEXT NOT NULL,                 -- plus_monthly | pro_annual | desktop_1_seat ...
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
  status TEXT NOT NULL DEFAULT 'pending_order', -- pending_order | pending_hold | available | cancelled | refunded
  paid_at INTEGER,
  available_at INTEGER,
  created_at INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_ref_conv_code ON referral_conversions(referral_code, status, created_at DESC);
CREATE INDEX IF NOT EXISTS idx_ref_conv_product ON referral_conversions(product, status, created_at DESC);

-- 6. Commission payout & GroundAtlas plan/key redemption requests (min bank payout 100,000 VND)
CREATE TABLE IF NOT EXISTS referral_payouts (
  id TEXT PRIMARY KEY,
  payout_code TEXT NOT NULL UNIQUE,      -- e.g. GAP1A2B3C (clean alphanumeric <= 20 chars for VietQR addInfo)
  referral_code TEXT NOT NULL,
  owner_user_id TEXT NOT NULL DEFAULT '',
  owner_email TEXT NOT NULL DEFAULT '',
  kind TEXT NOT NULL DEFAULT 'bank_transfer', -- bank_transfer | redeem_web_plus | redeem_web_pro | redeem_desktop_1seat
  amount_vnd INTEGER NOT NULL,
  bank_bin TEXT NOT NULL DEFAULT '',
  bank_name TEXT NOT NULL DEFAULT '',
  bank_account_no TEXT NOT NULL DEFAULT '',
  bank_account_name TEXT NOT NULL DEFAULT '',
  status TEXT NOT NULL DEFAULT 'requested',   -- requested | paid | fulfilled | rejected
  transfer_reference TEXT NOT NULL DEFAULT '',
  issued_reward TEXT NOT NULL DEFAULT '',
  admin_note TEXT NOT NULL DEFAULT '',
  reviewed_by TEXT NOT NULL DEFAULT '',
  created_at INTEGER NOT NULL,
  processed_at INTEGER
);

CREATE INDEX IF NOT EXISTS idx_ref_payouts_code ON referral_payouts(referral_code, status, created_at DESC);
CREATE INDEX IF NOT EXISTS idx_ref_payouts_status ON referral_payouts(status, created_at DESC);
