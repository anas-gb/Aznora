"""Structured diagnostics for Aznora validation."""

from __future__ import annotations

from dataclasses import asdict, dataclass
from typing import Literal

Severity = Literal["error", "warning"]


@dataclass(frozen=True)
class Diagnostic:
    severity: Severity
    code: str
    file: str
    path: str
    message: str

    def format_line(self) -> str:
        loc = f"{self.file}" + (f":{self.path}" if self.path else "")
        return f"[{self.severity.upper()}] {self.code} @ {loc}: {self.message}"

    def to_dict(self) -> dict[str, str]:
        return asdict(self)
