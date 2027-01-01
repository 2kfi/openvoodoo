# Source availability and repository visibility

OpenVoodoo publishes its source code publicly under the custom terms in the repository's [LICENSE](../LICENSE).

This is a **source-available** project, not an OSI-approved open-source project. The license file is not the standard MIT License; read its actual terms before copying, modifying, redistributing, or using the project. Repository visibility does not itself grant permissions beyond those terms.

## What GitHub can show

### Clones

For a public repository, GitHub exposes aggregate clone statistics:

1. Open **Insights → Traffic** on the repository.
2. Review **Clones** for total clones and unique cloners.
3. The data covers the most recent 14 days and is refreshed hourly.

The REST endpoint is:

`GET https://api.github.com/repos/2kfi/openvoodoo/traffic/clones`

The response contains aggregate counts and daily/weekly totals. It does not provide the GitHub usernames, IP addresses, or identities of individual cloners. Git fetches are not counted as full clones.

### Forks

GitHub-hosted public forks are identifiable:

- [OpenVoodoo forks](https://github.com/2kfi/openvoodoo/forks)
- [GitHub REST API: list forks](https://api.github.com/repos/2kfi/openvoodoo/forks)

The fork list exposes the fork repository and its GitHub owner. It does not reveal independent clones, mirrors hosted elsewhere, or copied source archives.

### Organization audit logs

GitHub Enterprise Cloud organizations have a `git.clone` audit event available through the audit-log REST API, audit-log streaming, or JSON/CSV exports. Git events have special access and retention rules; GitHub documents a seven-day retention period for Enterprise Cloud Git events.

OpenVoodoo currently belongs to the personal account `2kfi`, not an organization. This organization-level audit facility is therefore not a per-cloner tracking option for the current repository.

## Limits and controls

- Aggregate clone counts are not an identity list. No client-side or repository-side setting can turn public Git clones into a reliable per-person log on a standard personal repository.
- GitHub states that **any public repository can be forked**. A public repository cannot be made non-forkable through the repository's `allow_forking` setting.
- The `allow_forking` setting currently reads `true` for this repository, but that setting governs private-repository forking; it does not disable public forks. See [GitHub's fork policy](https://docs.github.com/en/pull-requests/reference/forks).
- To restrict who can access the source and create private forks, the repository would need to be private, with access granted to named collaborators. Owners can disallow forking of private repositories. Changing a public repository to private does not make existing public forks private; GitHub detaches those forks and they remain public. See [GitHub's visibility-change guidance](https://docs.github.com/en/repositories/managing-your-repositorys-settings-and-features/managing-repository-settings/setting-repository-visibility).
- A private repository with named collaborators gives control over who can access the source. It still should not be described as a complete per-clone audit system.
- This project does not embed hidden telemetry, tracking beacons, or code that reports a user's local clone activity.

For routine monitoring, use **Insights → Traffic** for aggregate clone activity and the **Forks** page/API for named GitHub forks.
