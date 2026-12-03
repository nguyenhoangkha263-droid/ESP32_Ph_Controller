import os
import subprocess

EDGE = r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"

ICONS = {
    'ph': """<svg viewBox='0 0 24 24' fill='none'>
      <defs>
        <linearGradient id='gph' x1='12' y1='2' x2='12' y2='22' gradientUnits='userSpaceOnUse'>
          <stop stop-color='#00f0ff'/><stop offset='1' stop-color='#0066cc'/>
        </linearGradient>
      </defs>
      <path d='M12 2.5C12 2.5 5 11.5 5 16a7 7 0 0 0 14 0c0-4.5-7-13.5-7-13.5z' fill='url(#gph)' stroke='#00e5ff' stroke-width='1.4'/>
      <path d='M8.5 13.5a4 4 0 0 1 3-3.2' stroke='#ffffff' stroke-width='1.5' stroke-linecap='round' opacity='0.85'/>
    </svg>""",

    'temp': """<svg viewBox='0 0 24 24' fill='none'>
      <path d='M8 4a2 2 0 0 1 4 0v9.2a4 4 0 1 1-4 0V4z' stroke='#38bdf8' stroke-width='1.5' fill='#081e3a'/>
      <circle cx='10' cy='17' r='2.5' fill='#ff4d4d'/>
      <path d='M10 9v6' stroke='#ff4d4d' stroke-width='2' stroke-linecap='round'/>
      <line x1='13' y1='6' x2='15' y2='6' stroke='#38bdf8' stroke-width='1.2' stroke-linecap='round'/>
      <line x1='13' y1='9' x2='15' y2='9' stroke='#38bdf8' stroke-width='1.2' stroke-linecap='round'/>
      <path d='M17 14c.8-.8 1.4-.8 2.2 0 .8.8 1.4.8 2.2 0' stroke='#00e5ff' stroke-width='1.5' stroke-linecap='round'/>
      <path d='M17 18c.8-.8 1.4-.8 2.2 0 .8.8 1.4.8 2.2 0' stroke='#00e5ff' stroke-width='1.5' stroke-linecap='round'/>
    </svg>""",

    'flow': """<svg viewBox='0 0 24 24' fill='none'>
      <path d='M2 9h4v6H2z' fill='#1e4976' stroke='#00e5ff' stroke-width='1.2'/>
      <path d='M6 10h3l3-2v8l-3-2H6z' fill='#0e3868' stroke='#00e5ff' stroke-width='1.2'/>
      <rect x='11' y='7.5' width='2' height='9' rx='1' fill='#00e5ff'/>
      <path d='M15 10c1.5-1 3-1 4.5 0s3 1 4.5 0' stroke='#00e5ff' stroke-width='1.5' stroke-linecap='round'/>
      <path d='M15 14c1.5-1 3-1 4.5 0s3 1 4.5 0' stroke='#38bdf8' stroke-width='1.5' stroke-linecap='round'/>
    </svg>""",

    'auto': """<svg viewBox='0 0 24 24' fill='none'>
      <circle cx='12' cy='12' r='9.5' stroke='#00e5ff' stroke-width='1.5' stroke-dasharray='3.5 2' fill='#0c294d'/>
      <circle cx='12' cy='12' r='6.5' stroke='#00e5ff' stroke-width='1.2'/>
      <text x='12' y='16' font-family='sans-serif' font-size='11' font-weight='900' fill='#00e5ff' text-anchor='middle'>A</text>
    </svg>""",

    'manual': """<svg viewBox='0 0 24 24' fill='none' stroke='#00e5ff' stroke-width='1.5' stroke-linecap='round' stroke-linejoin='round'>
      <path d='M12 4v8m0-8a1.5 1.5 0 0 0-3 0v7.5' fill='#0c294d'/>
      <path d='M9 11.5a1.5 1.5 0 0 0-3 0v3.5a6 6 0 0 0 12 0v-4a1.5 1.5 0 0 0-3 0v1m-3-1.5a1.5 1.5 0 0 0-3 0v1.5' fill='#0c294d'/>
    </svg>""",

    'measure': """<svg viewBox='0 0 24 24' fill='none'>
      <path d='M6 3v12M12 3v12' stroke='#00e5ff' stroke-width='1.8' stroke-linecap='round'/>
      <path d='M6 4a2 2 0 0 0-2 2v2M12 4a2 2 0 0 0-2 2v2' stroke='#00e5ff' stroke-width='1.5' stroke-linecap='round'/>
      <line x1='6' y1='7' x2='12' y2='7' stroke='#00e5ff' stroke-width='1.5'/>
      <line x1='6' y1='10' x2='12' y2='10' stroke='#00e5ff' stroke-width='1.5'/>
      <line x1='6' y1='13' x2='12' y2='13' stroke='#00e5ff' stroke-width='1.5'/>
      <path d='M2 17c2-1 4-1 6 0s4 1 6 0 4-1 6 0' stroke='#38bdf8' stroke-width='1.6' stroke-linecap='round'/>
      <path d='M2 20c2-1 4-1 6 0s4 1 6 0 4-1 6 0' stroke='#00e5ff' stroke-width='1.4' stroke-linecap='round'/>
    </svg>""",

    'pump_circ': """<svg viewBox='0 0 24 24' fill='none' stroke='#00e5ff'>
      <path d='M5 21h12' stroke-width='1.8' stroke-linecap='round'/>
      <rect x='4' y='7' width='8' height='11' rx='1.5' fill='#0d2b4e' stroke-width='1.5'/>
      <line x1='6.5' y1='9' x2='9.5' y2='9' stroke-width='1.2'/>
      <line x1='6.5' y1='12' x2='9.5' y2='12' stroke-width='1.2'/>
      <line x1='6.5' y1='15' x2='9.5' y2='15' stroke-width='1.2'/>
      <path d='M4 9a2 2 0 0 0 0 7' stroke-width='1.5' fill='#091e36'/>
      <path d='M12 10h4a3 3 0 0 1 3 3v2a3 3 0 0 1-3 3h-4z' fill='#092340' stroke-width='1.5'/>
      <path d='M15 10V5h3v5' stroke-width='1.5' fill='#0d2b4e'/>
      <line x1='14' y1='5' x2='19' y2='5' stroke-width='1.8' stroke-linecap='round'/>
      <line x1='19' y1='13' x2='22' y2='13' stroke-width='2' stroke-linecap='round'/>
    </svg>""",

    'pump_inc': """<svg viewBox='0 0 24 24' fill='none' stroke='#ff7043'>
      <path d='M5 21h12' stroke-width='1.8' stroke-linecap='round'/>
      <rect x='4' y='7' width='8' height='11' rx='1.5' fill='#3a1f18' stroke-width='1.5'/>
      <line x1='6.5' y1='9' x2='9.5' y2='9' stroke-width='1.2'/>
      <line x1='6.5' y1='12' x2='9.5' y2='12' stroke-width='1.2'/>
      <line x1='6.5' y1='15' x2='9.5' y2='15' stroke-width='1.2'/>
      <path d='M4 9a2 2 0 0 0 0 7' stroke-width='1.5' fill='#24120e'/>
      <path d='M12 10h4a3 3 0 0 1 3 3v2a3 3 0 0 1-3 3h-4z' fill='#28140f' stroke-width='1.5'/>
      <path d='M15 10V5h3v5' stroke-width='1.5' fill='#3a1f18'/>
      <line x1='14' y1='5' x2='19' y2='5' stroke-width='1.8' stroke-linecap='round'/>
      <line x1='19' y1='13' x2='22' y2='13' stroke-width='2' stroke-linecap='round'/>
    </svg>""",

    'pump_dec': """<svg viewBox='0 0 24 24' fill='none' stroke='#ab47bc'>
      <path d='M5 21h12' stroke-width='1.8' stroke-linecap='round'/>
      <rect x='4' y='7' width='8' height='11' rx='1.5' fill='#2f1538' stroke-width='1.5'/>
      <line x1='6.5' y1='9' x2='9.5' y2='9' stroke-width='1.2'/>
      <line x1='6.5' y1='12' x2='9.5' y2='12' stroke-width='1.2'/>
      <line x1='6.5' y1='15' x2='9.5' y2='15' stroke-width='1.2'/>
      <path d='M4 9a2 2 0 0 0 0 7' stroke-width='1.5' fill='#1e0c24'/>
      <path d='M12 10h4a3 3 0 0 1 3 3v2a3 3 0 0 1-3 3h-4z' fill='#240e2b' stroke-width='1.5'/>
      <path d='M15 10V5h3v5' stroke-width='1.5' fill='#2f1538'/>
      <line x1='14' y1='5' x2='19' y2='5' stroke-width='1.8' stroke-linecap='round'/>
      <line x1='19' y1='13' x2='22' y2='13' stroke-width='2' stroke-linecap='round'/>
    </svg>""",

    'tank': """<svg viewBox='0 0 24 24' fill='none'>
      <rect x='2' y='6' width='18' height='14' rx='3' stroke='#00e5ff' stroke-width='1.5' fill='#0a223f'/>
      <path d='M7 6V3h4v3' stroke='#00e5ff' stroke-width='1.5' fill='#0e325c'/>
      <line x1='4' y1='9' x2='6' y2='9' stroke='#38bdf8' stroke-width='1.2'/>
      <line x1='4' y1='13' x2='7' y2='13' stroke='#38bdf8' stroke-width='1.2'/>
      <line x1='4' y1='17' x2='6' y2='17' stroke='#38bdf8' stroke-width='1.2'/>
      <path d='M3 13c3-1 6 1 8 0s5-1 8 0v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z' fill='#0284c7' opacity='0.7'/>
      <line x1='16' y1='7' x2='16' y2='18' stroke='#94a3b8' stroke-width='1.2'/>
      <rect x='14.5' y='11' width='3' height='4' rx='0.8' fill='#00e676' stroke='#fff' stroke-width='0.6'/>
    </svg>""",

    'buzzer': """<svg viewBox='0 0 24 24' fill='none' stroke='#00e5ff'>
      <path d='M10 5L6 8H3v8h3l4 3V5z' fill='#0e325c' stroke-width='1.5' stroke-linejoin='round'/>
      <path d='M14 9a5 5 0 0 1 0 6' stroke-width='1.5' stroke-linecap='round'/>
      <path d='M17 6a9 9 0 0 1 0 12' stroke-width='1.5' stroke-linecap='round'/>
    </svg>""",

    'light_green': """<svg viewBox='0 0 24 24' fill='none'>
      <path d='M7 19h10v3H7z' fill='#1e293b' stroke='#475569' stroke-width='1.2'/>
      <line x1='5' y1='22' x2='19' y2='22' stroke='#64748b' stroke-width='1.5' stroke-linecap='round'/>
      <path d='M7 19V9a5 5 0 0 1 10 0v10z' fill='#00e676' fill-opacity='0.3' stroke='#00e676' stroke-width='1.5'/>
      <ellipse cx='12' cy='12' rx='2.5' ry='3.5' fill='#00e676'/>
      <line x1='7' y1='12' x2='17' y2='12' stroke='#00e676' stroke-width='1' opacity='0.7'/>
      <line x1='7' y1='15' x2='17' y2='15' stroke='#00e676' stroke-width='1' opacity='0.7'/>
    </svg>""",

    'light_yellow': """<svg viewBox='0 0 24 24' fill='none'>
      <path d='M7 19h10v3H7z' fill='#1e293b' stroke='#475569' stroke-width='1.2'/>
      <line x1='5' y1='22' x2='19' y2='22' stroke='#64748b' stroke-width='1.5' stroke-linecap='round'/>
      <path d='M7 19V9a5 5 0 0 1 10 0v10z' fill='#ffb300' fill-opacity='0.3' stroke='#ffb300' stroke-width='1.5'/>
      <ellipse cx='12' cy='12' rx='2.5' ry='3.5' fill='#ffb300'/>
      <line x1='7' y1='12' x2='17' y2='12' stroke='#ffb300' stroke-width='1' opacity='0.7'/>
      <line x1='7' y1='15' x2='17' y2='15' stroke='#ffb300' stroke-width='1' opacity='0.7'/>
    </svg>""",

    'light_red': """<svg viewBox='0 0 24 24' fill='none'>
      <path d='M7 19h10v3H7z' fill='#1e293b' stroke='#475569' stroke-width='1.2'/>
      <line x1='5' y1='22' x2='19' y2='22' stroke='#64748b' stroke-width='1.5' stroke-linecap='round'/>
      <path d='M7 19V9a5 5 0 0 1 10 0v10z' fill='#ef4444' fill-opacity='0.3' stroke='#ef4444' stroke-width='1.5'/>
      <ellipse cx='12' cy='12' rx='2.5' ry='3.5' fill='#ef4444'/>
      <line x1='7' y1='12' x2='17' y2='12' stroke='#ef4444' stroke-width='1' opacity='0.7'/>
      <line x1='7' y1='15' x2='17' y2='15' stroke='#ef4444' stroke-width='1' opacity='0.7'/>
    </svg>""",

    'alert_triangle': """<svg viewBox='0 0 24 24' fill='none'>
      <path d='M12 3.5L2 20.5h20L12 3.5z' fill='rgba(255, 179, 0, 0.15)' stroke='#ffb300' stroke-width='2' stroke-linejoin='round'/>
      <line x1='12' y1='9' x2='12' y2='14' stroke='#ffb300' stroke-width='2.2' stroke-linecap='round'/>
      <circle cx='12' cy='17.5' r='1.3' fill='#ffb300'/>
    </svg>"""
}

with open('tmp/preview_web.html', 'r', encoding='utf-8') as f:
    css = f.read().split('</style>')[0] + '</style></head><body><div class="container">'

# 1. Dashboard View
v1 = css + f"""
<div class='top-nav'>
  <div class='nav-title'>POOL CONTROL SYSTEM</div>
  <div class='wifi-pill'>STA 192.168.1.50</div>
</div>

<div class='metric-grid'>
  <div class='metric-card'>
    <div class='metric-icon'>{ICONS['ph']}</div>
    <div class='metric-val'>7.25</div>
    <div class='metric-unit'>pH</div>
  </div>
  <div class='metric-card'>
    <div class='metric-icon'>{ICONS['temp']}</div>
    <div class='metric-val'>28.5</div>
    <div class='metric-unit'>&deg;C</div>
  </div>
  <div class='metric-card'>
    <div class='metric-icon'>{ICONS['flow']}</div>
    <div class='metric-val'>15.0</div>
    <div class='metric-unit'>L/min</div>
  </div>
</div>

<div class='status-pill'>IN RANGE</div>

<button class='action-btn'>
  <div class='action-icon'>{ICONS['auto']}</div>
  <div class='action-text'>
    <div class='action-title'>AUTO</div>
    <div class='action-sub'>AUTOMATIC pH CONTROL</div>
  </div>
  <div class='action-arr'>&rsaquo;</div>
</button>

<button class='action-btn'>
  <div class='action-icon'>{ICONS['manual']}</div>
  <div class='action-text'>
    <div class='action-title'>MANUAL</div>
    <div class='action-sub'>MANUAL EQUIPMENT OVERRIDE</div>
  </div>
  <div class='action-arr'>&rsaquo;</div>
</button>

<button class='action-btn'>
  <div class='action-icon'>{ICONS['measure']}</div>
  <div class='action-text'>
    <div class='action-title'>MEASURE pH</div>
    <div class='action-sub'>START 90s PRECISION MEASUREMENT</div>
  </div>
  <div class='action-arr'>&rsaquo;</div>
</button>
</div></body></html>"""

with open('tmp/render_dashboard.html', 'w', encoding='utf-8') as f:
    f.write(v1)

# 2. Auto Mode View
v2 = css + f"""
<div class='top-nav'>
  <button class='btn-nav'>&lsaquo; BACK</button>
  <div class='nav-title'>AUTO MODE</div>
  <div class='wifi-pill'>STA</div>
</div>

<div class='sec-title'>pH Set Point</div>
<div class='slider-box'>
  <div class='slider-val'>7.20</div>
  <input type='range' min='700' max='800' value='720'>
  <div class='slider-labels'>
    <span>7.00</span>
    <span style='color:var(--cyan)'>CURRENT: 7.25</span>
    <span>8.00</span>
  </div>
</div>

<div class='status-pill'>IN RANGE</div>

<div class='sec-title'>Pumps Status</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['pump_circ']}</div>
  <div class='ctrl-name'>Circulation Pump</div>
  <span class='badge badge-run'>&#9679; RUNNING</span>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['pump_inc']}</div>
  <div class='ctrl-name'>pH+ Increase Pump</div>
  <span class='badge badge-stop'>&#9675; STOPPED</span>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['pump_dec']}</div>
  <div class='ctrl-name'>pH- Decrease Pump</div>
  <span class='badge badge-stop'>&#9675; STOPPED</span>
</div>

<div class='sec-title'>Tanks Level</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['tank']}</div>
  <div class='ctrl-name'>pH+ Chemical Tank</div>
  <span class='badge badge-run'>&#10004; SUFFICIENT</span>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['tank']}</div>
  <div class='ctrl-name'>pH- Chemical Tank</div>
  <span class='badge badge-run'>&#10004; SUFFICIENT</span>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['tank']}</div>
  <div class='ctrl-name'>Balance Water Tank</div>
  <span class='badge badge-run'>&#10004; SUFFICIENT</span>
</div>
</div></body></html>"""

with open('tmp/render_auto.html', 'w', encoding='utf-8') as f:
    f.write(v2)

# 3. Manual Mode View
v3 = css + f"""
<div class='top-nav'>
  <button class='btn-nav'>&lsaquo; BACK</button>
  <div class='nav-title'>MANUAL MODE</div>
  <div class='wifi-pill'>STA</div>
</div>

<div class='sec-title'>Pumps Control</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['pump_circ']}</div>
  <div class='ctrl-name'>Circulation Pump</div>
  <div class='tft-switch on'><div class='tft-switch-knob'></div><div class='tft-switch-label'>ON</div></div>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['pump_inc']}</div>
  <div class='ctrl-name'>pH+ Increase Pump</div>
  <div class='tft-switch'><div class='tft-switch-knob'></div><div class='tft-switch-label'>OFF</div></div>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['pump_dec']}</div>
  <div class='ctrl-name'>pH- Decrease Pump</div>
  <div class='tft-switch'><div class='tft-switch-knob'></div><div class='tft-switch-label'>OFF</div></div>
</div>

<div class='sec-title'>Buzzer &amp; Tanks</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['buzzer']}</div>
  <div class='ctrl-name'>Alarm Buzzer</div>
  <div class='tft-switch'><div class='tft-switch-knob'></div><div class='tft-switch-label'>OFF</div></div>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['tank']}</div>
  <div class='ctrl-name'>pH+ Chemical Tank</div>
  <span class='badge badge-run'>&#10004; SUFFICIENT</span>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['tank']}</div>
  <div class='ctrl-name'>pH- Chemical Tank</div>
  <span class='badge badge-run'>&#10004; SUFFICIENT</span>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['tank']}</div>
  <div class='ctrl-name'>Balance Water Tank</div>
  <span class='badge badge-run'>&#10004; SUFFICIENT</span>
</div>

<div class='sec-title'>Indicator Lights</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['light_green']}</div>
  <div class='ctrl-name'>Green Light</div>
  <div class='tft-switch on'><div class='tft-switch-knob'></div><div class='tft-switch-label'>ON</div></div>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['light_yellow']}</div>
  <div class='ctrl-name'>Yellow Light</div>
  <div class='tft-switch'><div class='tft-switch-knob'></div><div class='tft-switch-label'>OFF</div></div>
</div>
<div class='ctrl-row'>
  <div class='ctrl-icon'>{ICONS['light_red']}</div>
  <div class='ctrl-name'>Red Light</div>
  <div class='tft-switch'><div class='tft-switch-knob'></div><div class='tft-switch-label'>OFF</div></div>
</div>
</div></body></html>"""

with open('tmp/render_man.html', 'w', encoding='utf-8') as f:
    f.write(v3)

# 4. Alert Modal View
v4 = css + f"""
<div class='modal-overlay'>
  <div class='modal-card'>
    <div class='modal-pill'>pH ALERT</div>
    <div class='modal-icon'>{ICONS['alert_triangle']}</div>
    <div class='modal-title'>pH TOO HIGH</div>
    <div class='modal-desc'>Current pH is above safety limits (&gt; 7.80). Check chemical dosing and water parameters.</div>
    <button class='modal-btn'>DISMISS ALERT</button>
  </div>
</div>
</div></body></html>"""

with open('tmp/render_alert.html', 'w', encoding='utf-8') as f:
    f.write(v4)

for name in ['dashboard', 'auto', 'man', 'alert']:
    html_p = os.path.abspath(f'tmp/render_{name}.html').replace('\\', '/')
    img_p = os.path.abspath(f'tmp/out_{name}.png').replace('\\', '/')
    cmd = [EDGE, '--headless', '--disable-gpu', f'--screenshot={img_p}', '--window-size=440,780', f'file:///{html_p}']
    subprocess.run(cmd, check=True)
    print(f'Rendered {name}')
