import { SystemStatus } from './components/SystemStatus'

export default function App() {
  return (
    <div className="console">
      <header className="console-header">
        <h1>AstroVision</h1>
        <span className="subtitle">Orbital Analysis Console</span>
      </header>
      <p className="data-notice" role="note">
        Positions are calculated with SGP4 from public GP orbital elements. They are not live
        spacecraft telemetry.
      </p>
      <main>
        <SystemStatus />
      </main>
    </div>
  )
}
