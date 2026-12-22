// Self-contained Adobe Spectrum Monochrome Landing + VietQR Checkout (/) & Dark Monochrome Admin (/admin)

const MONO_LOGO_SVG = `<svg width="20" height="20" viewBox="0 0 48 48" fill="none" aria-hidden="true"><rect width="48" height="48" rx="12" fill="#131313"/><path transform="translate(6.4 6.4) scale(1.1)" d="m4 11 12-7 12 7-12 7-12-7Zm0 6 12 7 12-7M4 23l12 7 12-7" stroke="#ffffff" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/></svg>`;
const MONO_LOGO_DARK_SVG = `<svg width="20" height="20" viewBox="0 0 48 48" fill="none" aria-hidden="true"><rect width="48" height="48" rx="12" fill="#f5f5f5"/><path transform="translate(6.4 6.4) scale(1.1)" d="m4 11 12-7 12 7-12 7-12-7Zm0 6 12 7 12-7M4 23l12 7 12-7" stroke="#131313" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/></svg>`;

export function renderLandingHtml(): string {
  return `<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width, initial-scale=1" />
<meta name="robots" content="noindex,nofollow,noai,noimageai" />
<meta name="theme-color" content="#f7f7f7" />
<title>GroundAtlas Desktop v2.5.0 — Miễn phí 100% phi lợi nhuận</title>
<style>
  :root {
    --bg: #f7f7f7;
    --surface: #ffffff;
    --subtle: #f2f2f2;
    --ink: #131313;
    --ink-soft: #424242;
    --muted: #6e6e6e;
    --line: #e6e6e6;
    --line-strong: #d4d4d4;
    --ok: #007a4d;
    --ok-bg: #e7f6ee;
    --ok-line: #bce8d1;
    --shadow-sm: 0 2px 8px rgba(0, 0, 0, 0.035);
    --shadow-md: 0 12px 32px rgba(0, 0, 0, 0.055), 0 1px 2px rgba(0, 0, 0, 0.03);
  }
  *, *::before, *::after { box-sizing: border-box; }
  body {
    margin: 0;
    font-family: "Inter", "Segoe UI Variable Text", "Segoe UI", -apple-system, BlinkMacSystemFont, system-ui, sans-serif;
    background: var(--bg);
    color: var(--ink);
    line-height: 1.6;
    -webkit-font-smoothing: antialiased;
  }
  a { color: inherit; }
  button { font-family: inherit; }
  .wrap { max-width: 980px; margin: 0 auto; padding: 24px 20px 64px; }
  .nav {
    display: flex; align-items: center; justify-content: space-between; gap: 14px;
    background: rgba(255, 255, 255, 0.94); border: 1px solid var(--line);
    border-radius: 999px; padding: 9px 10px 9px 18px; margin-bottom: 24px; box-shadow: var(--shadow-sm);
  }
  .brand { font-size: 16px; font-weight: 700; letter-spacing: -0.4px; display: inline-flex; align-items: center; gap: 10px; text-decoration: none; }
  .brand svg { width: 26px; height: 26px; flex: none; }
  .tag { background: var(--ok-bg); color: var(--ok); border: 1px solid var(--ok-line); font-size: 11px; padding: 3px 9px; border-radius: 999px; font-weight: 700; }
  .nav-actions { display: flex; align-items: center; gap: 8px; }
  .nav-link {
    display: inline-flex; align-items: center; gap: 6px; padding: 8px 15px; border-radius: 999px;
    border: 1px solid var(--line); background: var(--surface); color: var(--ink);
    font-weight: 600; text-decoration: none; font-size: 13px;
  }
  .nav-link:hover { background: var(--subtle); }
  .nav-link-dark { background: var(--ink); border-color: var(--ink); color: #fff; }
  .nav-link-dark:hover { background: #2c2c2c; border-color: #2c2c2c; }

  .hero {
    background: var(--surface); border: 1px solid var(--line); border-radius: 24px;
    padding: 36px; margin-bottom: 22px; box-shadow: var(--shadow-md);
  }
  .free-pill {
    display: inline-flex; align-items: center; gap: 8px;
    background: var(--ok-bg); color: var(--ok); border: 1px solid var(--ok-line);
    border-radius: 999px; padding: 6px 14px; font-size: 12.5px; font-weight: 700; margin-bottom: 18px;
  }
  .dot { width: 7px; height: 7px; border-radius: 50%; background: var(--ok); }
  h1 { margin: 0 0 12px; font-size: clamp(28px, 4vw, 40px); font-weight: 700; line-height: 1.14; letter-spacing: -0.04em; }
  .sub { color: var(--muted); margin: 0 0 22px; font-size: 15px; max-width: 760px; }
  .sub strong { color: var(--ink); }
  .sub code { background: var(--subtle); border: 1px solid var(--line); padding: 1px 6px; border-radius: 6px; font-size: 13px; color: var(--ink); }
  .cta-row { display: flex; flex-wrap: wrap; gap: 10px; margin-bottom: 18px; }
  .btn {
    display: inline-flex; align-items: center; justify-content: center; gap: 8px;
    padding: 12px 20px; border-radius: 999px; font-size: 14px; font-weight: 600;
    text-decoration: none; cursor: pointer; border: 1px solid var(--line-strong); background: var(--surface); color: var(--ink);
  }
  .btn:hover { background: var(--subtle); }
  .btn-primary { background: var(--ink); border-color: var(--ink); color: #fff; }
  .btn-primary:hover { background: #2c2c2c; }
  .notice {
    padding: 14px 18px; border-radius: 14px; background: var(--bg); border: 1px solid var(--line);
    font-size: 13px; color: var(--ink-soft);
  }

  .support {
    background: var(--surface); border: 1px solid var(--line); border-radius: 24px;
    padding: 32px; display: grid; grid-template-columns: 1.15fr 0.85fr; gap: 28px; box-shadow: var(--shadow-md);
  }
  .support h2 { margin: 0 0 10px; font-size: 22px; letter-spacing: -0.025em; }
  .support p { margin: 0 0 14px; font-size: 13.5px; color: var(--muted); }
  .feats { margin: 0 0 16px; padding-left: 18px; font-size: 13.5px; color: var(--ink-soft); }
  .feats li { margin-bottom: 8px; }
  .thanks {
    padding: 16px 18px; border-radius: 16px; background: #f3f9f5; border: 1px solid var(--ok-line);
    font-size: 13px; color: #205239;
  }
  .thanks strong { display: block; color: #0f4c2f; margin-bottom: 4px; }
  .qr-panel {
    text-align: center; background: var(--bg); border: 1px solid var(--line); border-radius: 18px;
    padding: 22px 20px; display: flex; flex-direction: column; align-items: center;
  }
  .qr-panel img { max-width: 220px; border-radius: 14px; border: 1px solid var(--line); background: #fff; padding: 8px; margin-bottom: 12px; }
  .bank-meta { font-size: 13px; color: var(--ink-soft); margin: 0 0 12px; line-height: 1.7; }
  .bank-meta code { background: #fff; border: 1px solid var(--line); padding: 2px 7px; border-radius: 6px; font-weight: 600; color: var(--ink); }
  .copy-btn {
    border: 1px solid var(--line-strong); background: var(--surface); color: var(--ink);
    border-radius: 999px; padding: 8px 16px; font-size: 12.5px; font-weight: 600; cursor: pointer;
  }
  .copy-btn:hover { background: var(--subtle); }
  .site-foot {
    margin-top: 24px; padding: 0 8px; display: flex; justify-content: space-between; align-items: center;
    flex-wrap: wrap; gap: 12px; font-size: 12px; color: var(--muted);
  }
  .site-foot a { text-decoration: none; border-bottom: 1px solid var(--line-strong); }
  @media (max-width: 760px) {
    .hero, .support { padding: 22px 18px; border-radius: 20px; }
    .support { grid-template-columns: 1fr; }
    .nav { border-radius: 18px; flex-wrap: wrap; }
  }
</style>
</head>
<body>
<div class="wrap">
  <header class="nav">
    <a class="brand" href="https://groundatlas.groundatlas.workers.dev/products.html">${MONO_LOGO_SVG}<span>GroundAtlas Desktop</span><span class="tag">v2.5 Free 100%</span></a>
    <div class="nav-actions">
      <a class="nav-link" href="https://groundatlas.groundatlas.workers.dev/">Bản Web (Free)</a>
      <a class="nav-link nav-link-dark" id="dlLink" href="https://github.com/hienkhang2004-coder/GroundAtlas/raw/main/GroundAtlas-Desktop-2.5.0-Setup.exe">↓ Tải v2.5.0</a>
    </div>
  </header>

  <section class="hero">
    <div class="free-pill"><span class="dot" aria-hidden="true"></span> CHÍNH THỨC MIỄN PHÍ 100% · PHI LỢI NHUẬN CHO CỘNG ĐỒNG</div>
    <h1>GroundAtlas Desktop v2.5.0<br>Mở khóa trọn vẹn · Không cần mã bản quyền</h1>
    <p class="sub">Từ phiên bản <strong>v2.5.0</strong>, cả <strong>GroundAtlas Desktop</strong> (C++20 / OpenGL 3.3 / 180Hz) và <strong>GroundAtlas Web</strong> chính thức hoạt động phi lợi nhuận cho cộng đồng sinh viên &amp; kiến trúc sư. Nếu máy bạn đang dùng bản <code>2.3.x</code> hoặc <code>2.4.0</code>, chỉ cần tải bộ cài mới bên dưới và cài đè — toàn bộ tính năng xuất <code>.SKP</code>, <code>.DXF</code>, <code>.BLEND</code>, 4K/8K và nhập 3D sẽ được mở khóa ngay mà không cần mua hay nhập key.</p>
    <div class="cta-row">
      <a class="btn btn-primary" id="dlPrimary" href="https://github.com/hienkhang2004-coder/GroundAtlas/raw/main/GroundAtlas-Desktop-2.5.0-Setup.exe">↓ Tải bộ cài Windows v2.5.0 (.exe · Miễn phí)</a>
      <a class="btn" href="https://github.com/hienkhang2004-coder/GroundAtlas/raw/main/GroundAtlas-Desktop-2.5.0-Portable-Win64.zip">↓ Bản Portable không cần cài (.zip)</a>
      <a class="btn" href="https://groundatlas.groundatlas.workers.dev/">Mở bản Web ↗</a>
    </div>
    <div class="notice">
      <strong>Lưu ý Windows SmartScreen:</strong> Vì đây là dự án độc lập phi lợi nhuận (chưa mua chứng chỉ EV Code Signing), lần mở đầu Windows có thể hiện bảng cảnh báo xanh — chỉ cần chọn <b>More info → Run anyway</b> để cài đặt bình thường. Toàn bộ SHA-256 kiểm chứng đều công khai trên <a href="https://github.com/hienkhang2004-coder/GroundAtlas" target="_blank" rel="noopener"><b>GitHub GroundAtlas</b></a>.
    </div>
  </section>

  <section class="support">
    <div>
      <h2>Ủng hộ dự án (hoàn toàn tự nguyện)</h2>
      <p>Bạn không bao giờ bị giới hạn tính năng hay bắt buộc đóng góp. Nếu GroundAtlas giúp đồ án của bạn tiết kiệm thời gian, bạn có thể mời tác giả một ly cà phê để duy trì máy chủ dữ liệu &amp; bản đồ.</p>
      <ul class="feats">
        <li><strong>SketchUp .SKP gốc chuẩn render:</strong> 5 Scene sẵn, gờ parapet, 29 mẫu cây 2D pastel, xe hơi &amp; người low-poly.</li>
        <li><strong>AutoCAD .DXF 21 lớp &amp; Blender 5.2 .BLEND:</strong> LTYPE, vỉa hè gộp sạch, khung tên tỷ lệ, 5 Collection chuẩn.</li>
        <li><strong>Đầy đủ định dạng 3D &amp; In 3D:</strong> PBR .GLB, .OBJ/.MTL, .DAE, .STL 200mm kín khối, .SVG 13 lớp &amp; Laser Cut.</li>
        <li><strong>Nhập mô hình 3D trực tiếp:</strong> Kéo thả .SKP / .DAE / .OBJ / .GLB tới 1,5 triệu tam giác vào bối cảnh thật.</li>
      </ul>
      <div class="thanks">
        <strong>Tri ân những người ủng hộ sớm (Early Supporters)</strong>
        Cảm ơn chân thành các anh chị kiến trúc sư và các bạn sinh viên đã mua bản quyền ủng hộ dự án trong giai đoạn đầu. Sự đóng góp của mọi người đã giúp dự án có nguồn lực hạ tầng để mở miễn phí 100% cho cả cộng đồng.
      </div>
    </div>
    <div class="qr-panel">
      <img src="https://img.vietqr.io/image/970422-0978786930-compact2.png?addInfo=UNG%20HO%20GROUNDATLAS&amp;accountName=BACH%20THAI%20KHANG" alt="VietQR Ủng hộ GroundAtlas" />
      <p class="bank-meta">
        <strong>MB Bank · 0978786930</strong><br>
        Chủ TK: <strong>BẠCH THÁI KHANG</strong><br>
        Nội dung: <code>UNG HO GROUNDATLAS</code>
      </p>
      <button type="button" class="copy-btn" id="copyStkBtn">Sao chép số tài khoản</button>
    </div>
  </section>

  <footer class="site-foot">
    <span>© 2026 GroundAtlas · Free Non-Profit Community Edition</span>
    <span><a href="https://github.com/hienkhang2004-coder/GroundAtlas">GitHub</a> · <a href="https://groundatlas.groundatlas.workers.dev/releases.html">Nhật ký bản dựng</a></span>
  </footer>
</div>
<script>
const copyBtn = document.getElementById('copyStkBtn');
if (copyBtn) {
  copyBtn.onclick = () => {
    navigator.clipboard?.writeText('0978786930');
    copyBtn.textContent = 'Đã sao chép 0978786930 ✓';
    setTimeout(() => { copyBtn.textContent = 'Sao chép số tài khoản'; }, 2000);
  };
}
fetch('/v1/pricing').then(r => r.ok ? r.json() : null).then(d => {
  if (d && d.download_url) {
    document.getElementById('dlLink').href = d.download_url;
    document.getElementById('dlPrimary').href = d.download_url;
  }
}).catch(() => {});
</script>
</body>
</html>`;
}

export function renderAdminHtml(): string {
  return `<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width, initial-scale=1" />
<meta name="robots" content="noindex,nofollow,noai,noimageai" />
<meta name="theme-color" content="#141414" />
<title>GroundAtlas Admin</title>
<style>
  :root {
    --bg: #141414;
    --surface: #1f1f1f;
    --subtle: #282828;
    --ink: #f5f5f5;
    --muted: #969696;
    --line: #2e2e2e;
    --line-strong: #3d3d3d;
    --focus: #3b63fb;
    --ok: #34d399;
  }
  *, *::before, *::after { box-sizing: border-box; }
  body {
    font-family: "Inter", "Segoe UI Variable Text", "Segoe UI", system-ui, sans-serif;
    background: var(--bg);
    color: var(--ink);
    margin: 0;
    padding: 24px 20px 64px;
    -webkit-font-smoothing: antialiased;
  }
  .wrap { max-width: 1120px; margin: 0 auto; }
  .top {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 14px;
    flex-wrap: wrap;
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 999px;
    padding: 10px 14px 10px 20px;
    margin-bottom: 20px;
  }
  .brand { display: inline-flex; align-items: center; gap: 10px; font-size: 16px; font-weight: 700; letter-spacing: -0.3px; }
  .brand svg { width: 24px; height: 24px; }
  .card {
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 20px;
    padding: 22px 24px;
    margin-bottom: 16px;
  }
  .card h3 { margin: 0 0 14px; font-size: 16px; font-weight: 600; letter-spacing: -0.02em; }
  .row { display: flex; gap: 10px; flex-wrap: wrap; align-items: center; }
  input, select {
    background: var(--bg);
    color: var(--ink);
    border: 1px solid var(--line-strong);
    border-radius: 10px;
    padding: 9px 12px;
    font-size: 13px;
  }
  input:focus, select:focus { outline: 2px solid var(--focus); outline-offset: 1px; }
  button {
    background: #f5f5f5;
    color: #131313;
    border: 1px solid #f5f5f5;
    border-radius: 999px;
    padding: 8px 16px;
    font-size: 13px;
    font-weight: 600;
    cursor: pointer;
    transition: background .15s ease;
  }
  button:hover { background: #e0e0e0; }
  button.sec {
    background: var(--subtle);
    color: var(--ink);
    border-color: var(--line-strong);
  }
  button.sec:hover { background: #333333; }
  table { width: 100%; border-collapse: collapse; font-size: 13px; margin-top: 8px; }
  th, td { text-align: left; padding: 11px 10px; border-bottom: 1px solid var(--line); }
  th { color: var(--muted); font-size: 11px; text-transform: uppercase; letter-spacing: 0.05em; font-weight: 600; }
  .kpi { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 14px; margin-bottom: 16px; }
  .kpi .card { margin: 0; padding: 18px 20px; }
  .kpi-label { font-size: 12px; color: var(--muted); margin-bottom: 6px; }
  .val { font-size: 24px; font-weight: 700; color: var(--ink); letter-spacing: -0.03em; font-variant-numeric: tabular-nums; }
  code { background: var(--bg); border: 1px solid var(--line); padding: 3px 8px; border-radius: 7px; font-family: ui-monospace, Consolas, monospace; font-size: 12px; }
  .status-pill { display: inline-flex; align-items: center; gap: 6px; font-size: 12px; color: var(--ok); background: rgba(52, 211, 153, 0.1); border: 1px solid rgba(52, 211, 153, 0.25); padding: 4px 10px; border-radius: 999px; }
  @media (max-width: 800px) { .kpi { grid-template-columns: repeat(2, 1fr); } .top { border-radius: 18px; } }
</style>
</head>
<body>
<div class="wrap">
  <div class="top">
    <div class="brand">${MONO_LOGO_DARK_SVG}<span>GroundAtlas · Quản trị Bản quyền Seat</span></div>
    <div class="row">
      <span id="status" class="status-pill">Đang tải…</span>
      <button class="sec" onclick="loadOverview()">Làm mới</button>
      <button class="sec" onclick="logout()">Đăng xuất</button>
    </div>
  </div>

  <div class="kpi" id="kpiRow">
    <div class="card"><div class="kpi-label">Tổng doanh thu</div><div class="val" id="kRev">0 đ</div></div>
    <div class="card"><div class="kpi-label">Đơn đã thanh toán</div><div class="val" id="kOrd">0</div></div>
    <div class="card"><div class="kpi-label">Tổng Seat đã bán</div><div class="val" id="kSeats">0</div></div>
    <div class="card"><div class="kpi-label">Đợt mở bán hiện tại</div><div class="val" id="kBatch" style="font-size:15px;">—</div></div>
  </div>

  <div class="card" id="createCard">
    <h3>Tạo nhanh License Key mới (Tặng / Bán tay / B2B)</h3>
    <div class="row">
      <input id="cEmail" placeholder="Email khách" />
      <input id="cName" placeholder="Tên / Studio" />
      <select id="cSeats"><option value="1">1 Seat</option><option value="3">3 Seats</option><option value="5">5 Seats</option><option value="10">10 Seats</option></select>
      <input id="cAmt" type="number" placeholder="Số tiền VND" value="99000" />
      <label style="font-size:13px;color:var(--muted);display:inline-flex;align-items:center;gap:6px;"><input id="cPaid" type="checkbox" checked /> Tính vào slot thật</label>
      <button onclick="createKey()">+ Sinh Key ngay</button>
    </div>
    <div id="newKeyOut" style="margin-top:12px;"></div>
  </div>

  <div class="card" id="licCard">
    <h3>Danh sách License Keys</h3>
    <table><thead><tr><th>Key</th><th>Email</th><th>Seats</th><th>Swap</th><th>Trạng thái</th><th>Thao tác</th></tr></thead><tbody id="licBody"></tbody></table>
  </div>

  <div class="card" id="gpuCard">
    <div style="display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap;margin-bottom:8px;">
      <h3 style="margin:0;">Sức khỏe GPU &amp; Tương thích phần cứng (Telemetry ẩn danh)</h3>
      <span id="gpuSummary" class="status-pill">0 thiết bị</span>
    </div>
    <table><thead><tr><th>GPU · OpenGL</th><th>Bản</th><th>Chế độ</th><th>Màn hình / RAM</th><th>gl_error</th><th>Watchdog</th><th>Cập nhật</th></tr></thead><tbody id="gpuBody"></tbody></table>
  </div>
</div>

<script>
const fmt = n => new Intl.NumberFormat('vi-VN').format(n) + ' đ';
const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const api = (url, opts = {}) => fetch(url, { credentials: 'same-origin', headers: { 'Content-Type': 'application/json' }, ...opts });

async function loadOverview() {
  const res = await api('/v1/admin/overview');
  if (!res.ok) { document.getElementById('status').textContent = 'Phiên hết hạn'; return; }
  const d = await res.json();
  document.getElementById('status').textContent = 'Phiên bảo mật (HttpOnly)';
  document.getElementById('kRev').textContent = fmt(d.revenue_vnd);
  document.getElementById('kOrd').textContent = d.paid_orders;
  document.getElementById('kSeats').textContent = d.pricing.total_seats_sold;
  document.getElementById('kBatch').textContent = d.pricing.batch_name + (d.pricing.seat_quota > 0 ? (' · Còn ' + d.pricing.remaining_in_batch) : '');
  const tb = document.getElementById('licBody');
  tb.innerHTML = '';
  for (const l of d.licenses) {
    const tr = document.createElement('tr');
    const nextSt = l.status === 'active' ? 'revoked' : 'active';
    tr.innerHTML = '<td><code>' + esc(l.key_masked) + '</code></td><td>' + esc(l.buyer_email || '—') + '</td>'
      + '<td>' + Number(l.active_seats) + ' / ' + Number(l.max_seats) + '</td>'
      + '<td>' + Number(l.swap_count) + '/2</td>'
      + '<td>' + esc(l.status) + '</td>'
      + '<td><button class="sec" data-act="reset">Reset máy</button> <button class="sec" data-act="toggle">' + (l.status === 'active' ? 'Khóa' : 'Mở lại') + '</button></td>';
    tr.querySelector('[data-act="reset"]').onclick = () => resetSeats(l.id);
    tr.querySelector('[data-act="toggle"]').onclick = () => toggleRevoke(l.id, nextSt);
    tb.appendChild(tr);
  }
  const gh = d.gpu_health || { total_devices: 0, healthy_devices: 0, fallback_devices: 0, error_devices: 0, devices: [] };
  document.getElementById('gpuSummary').textContent = gh.healthy_devices + ' ổn định · ' + gh.fallback_devices + ' tự hạ chế độ · ' + gh.error_devices + ' lỗi GL';
  const gb = document.getElementById('gpuBody');
  gb.innerHTML = '';
  if (!gh.devices || gh.devices.length === 0) {
    gb.innerHTML = '<tr><td colspan="7" style="color:var(--muted);">Chưa có dữ liệu telemetry GPU từ bản v2.3.3 trở lên.</td></tr>';
  } else {
    for (const g of gh.devices) {
      const tr = document.createElement('tr');
      const dt = g.updated_at ? new Date(g.updated_at * 1000).toLocaleString('vi-VN') : '—';
      const errColor = Number(g.gl_error || 0) !== 0 ? '#f87171' : (g.fallback_reason ? '#fbbf24' : '#34d399');
      tr.innerHTML = '<td><strong>' + esc(g.gpu_renderer || 'Unknown') + '</strong><div style="font-size:11px;color:var(--muted);">' + esc(g.gl_version || '') + '</div></td>'
        + '<td><code>' + esc(g.app_version || '') + '</code></td>'
        + '<td>' + esc(g.compat_mode || 'auto') + ' · ' + esc(g.effective_tier || '') + '</td>'
        + '<td>' + Number(g.dpi_percent || 100) + '% · ' + Number(g.display_hz || 60) + 'Hz · ' + Number(g.ram_gb || 0) + 'GB</td>'
        + '<td style="color:' + errColor + ';font-weight:600;">' + Number(g.gl_error || 0) + '</td>'
        + '<td>' + esc(g.fallback_reason || 'OK') + '</td>'
        + '<td style="color:var(--muted);font-size:12px;">' + esc(dt) + '</td>';
      gb.appendChild(tr);
    }
  }
}

async function createKey() {
  const res = await api('/v1/admin/licenses', {
    method: 'POST',
    body: JSON.stringify({
      buyer_email: document.getElementById('cEmail').value.trim(),
      buyer_name: document.getElementById('cName').value.trim(),
      max_seats: Number(document.getElementById('cSeats').value),
      amount_vnd: Number(document.getElementById('cAmt').value || 0),
      count_as_paid_order: document.getElementById('cPaid').checked
    })
  });
  const d = await res.json();
  if (d.ok) {
    document.getElementById('newKeyOut').innerHTML = 'Key vừa tạo (chỉ hiện 1 lần): <code style="font-size:17px;color:#34d399;">' + esc(d.license_key) + '</code> (' + Number(d.max_seats) + ' seats)';
    loadOverview();
  }
}

async function resetSeats(id) {
  await api('/v1/admin/licenses/' + encodeURIComponent(id) + '/reset-seats', { method: 'POST' });
  loadOverview();
}
async function toggleRevoke(id, status) {
  await api('/v1/admin/licenses/' + encodeURIComponent(id) + '/revoke', { method: 'POST', body: JSON.stringify({ status }) });
  loadOverview();
}
async function logout() {
  await api('/v1/admin/logout', { method: 'POST' });
  location.href = '/';
}
loadOverview();
</script>
</body>
</html>`;
}
