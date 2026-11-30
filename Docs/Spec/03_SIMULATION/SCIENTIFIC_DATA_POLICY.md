# Scientific Data Policy

## Data categories

Every dataset and object property must carry provenance:
- source organization/catalog
- source URL or publication identifier
- retrieval date (if applicable)
- license / usage terms
- original units
- coordinate frame and epoch
- transformation applied
- confidence / uncertainty when available
- classification: observed, derived, approximate, procedural, fictional

## Rules

- Do not scrape or redistribute datasets without checking license and terms.
- Do not fabricate missing scientific values.
- Keep null/unknown distinct from zero.
- Store raw source values and transformed normalized values separately.
- Record catalog version and import script version.
- Provide an in-app indication when data is approximate or procedural.
- Keep a clear boundary between real catalog objects and generated content.

## Initial data strategy

Start with a small hand-reviewed solar-system fixture for engineering tests. Later, add importers for selected open astronomical datasets only after license, format, coordinate frame, and provenance review. Do not bundle a huge catalog into the first prototype.
